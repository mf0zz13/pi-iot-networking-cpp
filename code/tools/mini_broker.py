#!/usr/bin/env python3
"""A small MQTT 3.1.1 broker for offline tests. Python standard library only.

Supports QoS 0 and 1, retained messages, last will, + and # wildcards, keep-alive
enforcement, persistent sessions (clean_session=false), TLS and client certificates.
Does not support QoS 2, users/passwords (it accepts any) or saving to disk.
It is a test tool: use mosquitto for anything real.

  mini_broker.py --port 0                       prints "PORT <n>", then serves
  mini_broker.py --cert server.pem --key server.key             TLS
  mini_broker.py --cert ... --key ... --ca ca.pem   TLS, client certificate required

Everything runs in one thread (asyncio), so there are no locks to reason about.
"""
import argparse
import asyncio
import collections
import signal
import ssl
import sys

CONNECT, CONNACK, PUBLISH, PUBACK, SUBSCRIBE, SUBACK = 1, 2, 3, 4, 8, 9
UNSUBSCRIBE, UNSUBACK, PINGREQ, PINGRESP, DISCONNECT = 10, 11, 12, 13, 14
MAX_PACKET = 1 << 20        # refuse anything larger than 1 MiB
MAX_UNSENT = 4 << 20        # drop a client that will not read its messages
MAX_QUEUED = 1000           # QoS 1 messages kept for one offline session


class ProtocolError(Exception):
    """The client broke the rules; the only answer in MQTT 3.1.1 is to hang up."""


# --- encoding and decoding ----------------------------------------------------

def packet(kind, flags, body):
    length, out = len(body), bytearray([kind << 4 | flags])
    while True:
        length, digit = divmod(length, 128)
        out.append(digit | (0x80 if length else 0))
        if not length:
            return bytes(out) + body


def text(value):
    raw = value.encode()
    return len(raw).to_bytes(2, "big") + raw


class Reader:
    def __init__(self, data):
        self.data, self.pos = data, 0

    def take(self, count):
        if self.pos + count > len(self.data):
            raise ProtocolError("packet is shorter than it claims")
        self.pos += count
        return self.data[self.pos - count:self.pos]

    def u8(self):
        return self.take(1)[0]

    def u16(self):
        return int.from_bytes(self.take(2), "big")

    def blob(self):
        return self.take(self.u16())

    def text(self):
        try:
            value = self.blob().decode()
        except UnicodeDecodeError:
            raise ProtocolError("text is not UTF-8") from None
        if "\0" in value:
            raise ProtocolError("text contains a NUL")
        return value

    def rest(self):
        return self.take(len(self.data) - self.pos)

    def done(self):
        return self.pos == len(self.data)


async def read_packet(stream):
    first = (await stream.readexactly(1))[0]
    length = 0
    for i in range(4):
        digit = (await stream.readexactly(1))[0]
        length |= (digit & 0x7F) << (7 * i)
        if not digit & 0x80:
            break
    else:
        raise ProtocolError("remaining length is longer than 4 bytes")
    if length > MAX_PACKET:
        raise ProtocolError(f"packet of {length} bytes is too big")
    kind, flags = first >> 4, first & 0x0F
    if kind != PUBLISH and flags != (2 if kind in (SUBSCRIBE, UNSUBSCRIBE) else 0):
        raise ProtocolError(f"bad flags {flags} on packet type {kind}")
    return kind, flags, Reader(await stream.readexactly(length))


# --- topics -------------------------------------------------------------------

def valid_topic(topic):
    return 0 < len(topic) and "+" not in topic and "#" not in topic


def valid_filter(topic_filter):
    levels = topic_filter.split("/")
    return topic_filter != "" and all(
        level in ("+", "#") or ("+" not in level and "#" not in level) for level in levels
    ) and "#" not in levels[:-1]


def matches(topic_filter, topic):
    if topic.startswith("$") and topic_filter[0] in "+#":
        return False
    want, have = topic_filter.split("/"), topic.split("/")
    for i, level in enumerate(want):
        if level == "#":
            return True                         # also matches the parent level
        if i >= len(have) or level not in ("+", have[i]):
            return False
    return len(want) == len(have)


# --- the broker ---------------------------------------------------------------

class Session:
    """What the broker remembers about a client id, connected or not."""

    def __init__(self, client_id, clean):
        self.client_id, self.clean = client_id, clean
        self.filters = {}                       # filter -> granted QoS
        self.unacked = collections.OrderedDict()  # packet id -> (topic, payload, retain)
        self.last_id = 0
        self.writer = None                      # None while offline

    def next_id(self):
        while True:
            self.last_id = self.last_id % 65535 + 1     # 1..65535, never 0
            if self.last_id not in self.unacked:
                return self.last_id

    def send(self, data):
        if self.writer is None or self.writer.is_closing():
            return
        if self.writer.transport.get_write_buffer_size() > MAX_UNSENT:
            self.writer.transport.abort()
            return
        self.writer.write(data)

    def send_publish(self, topic, payload, retain, packet_id=0, dup=False):
        flags = (8 if dup else 0) | (2 if packet_id else 0) | (1 if retain else 0)
        ident = packet_id.to_bytes(2, "big") if packet_id else b""
        self.send(packet(PUBLISH, flags, text(topic) + ident + payload))

    def deliver(self, topic, payload, qos, retain):
        if qos == 0:
            self.send_publish(topic, payload, retain)
        elif len(self.unacked) < MAX_QUEUED:
            packet_id = self.next_id()
            self.unacked[packet_id] = (topic, payload, retain)
            self.send_publish(topic, payload, retain, packet_id)


class Broker:
    def __init__(self, verbose):
        self.sessions = {}      # client id -> Session
        self.retained = {}      # topic -> (payload, qos)
        self.verbose = verbose
        self.anonymous = 0

    def log(self, *words):
        if self.verbose:
            print(*words, file=sys.stderr, flush=True)

    def publish(self, topic, payload, qos, retain):
        if retain:
            if payload:
                self.retained[topic] = (payload, qos)
            else:
                self.retained.pop(topic, None)  # empty retained message = forget it
        for session in list(self.sessions.values()):
            granted = [q for f, q in session.filters.items() if matches(f, topic)]
            if granted:                         # overlapping filters: deliver once
                session.deliver(topic, payload, min(qos, max(granted)), False)

    async def serve_client(self, reader, writer):
        session, will = None, None
        name = str(writer.get_extra_info("peername"))
        try:
            kind, _, body = await asyncio.wait_for(read_packet(reader), 10)
            if kind != CONNECT:
                raise ProtocolError("the first packet must be CONNECT")
            session, will, keep_alive = self.open_session(body, writer)
            name = session.client_id
            self.log(name, "connected")
            # The rule in the standard: hang up after 1.5 keep-alive periods of silence.
            patience = keep_alive * 1.5 if keep_alive else None
            while True:
                kind, flags, body = await asyncio.wait_for(read_packet(reader), patience)
                if kind == DISCONNECT:
                    will = None                 # a polite goodbye cancels the will
                    break
                self.handle(session, kind, flags, body)
                await writer.drain()
        except ProtocolError as problem:
            self.log(name, "protocol error:", problem)
        except (TimeoutError, asyncio.TimeoutError):
            self.log(name, "went silent")
        except (OSError, asyncio.IncompleteReadError, ssl.SSLError):
            self.log(name, "connection lost")
        finally:
            if session and session.writer is writer:    # not taken over by a newer one
                session.writer = None
                if session.clean:
                    self.sessions.pop(session.client_id, None)
            if will:
                self.publish(*will)
            writer.close()
            self.log(name, "gone")

    def open_session(self, body, writer):
        if body.text() != "MQTT" or body.u8() != 4:
            writer.write(packet(CONNACK, 0, b"\x00\x01"))
            raise ProtocolError("only MQTT 3.1.1 is supported")
        flags, keep_alive, client_id = body.u8(), body.u16(), body.text()
        clean, has_will = bool(flags & 0x02), bool(flags & 0x04)
        if flags & 0x01 or (flags & 0x40 and not flags & 0x80):
            raise ProtocolError("bad connect flags")
        will = None
        if has_will:
            topic, payload = body.text(), body.blob()
            if not valid_topic(topic) or (flags >> 3 & 3) == 3:
                raise ProtocolError("bad will")
            will = (topic, payload, min(flags >> 3 & 3, 1), bool(flags & 0x20))
        elif flags & 0x38:
            raise ProtocolError("will flags without a will")
        if flags & 0x80:
            body.text()                         # user name: accepted, not checked
        if flags & 0x40:
            body.blob()                         # password: likewise
        if not body.done():
            raise ProtocolError("extra bytes after CONNECT")
        if not client_id:
            if not clean:
                writer.write(packet(CONNACK, 0, b"\x00\x02"))
                raise ProtocolError("a persistent session needs a client id")
            self.anonymous += 1
            client_id = f"anonymous-{self.anonymous}"

        old = self.sessions.get(client_id)
        if old and old.writer:                  # same id twice: the newer one wins
            old.writer.close()
            old.writer = None
        if old and not clean and not old.clean:
            session, present = old, True
        else:
            session, present = Session(client_id, clean), False
            self.sessions[client_id] = session
        session.writer = writer
        session.send(packet(CONNACK, 0, bytes([present, 0])))
        for packet_id, (topic, payload, retain) in session.unacked.items():
            session.send_publish(topic, payload, retain, packet_id, dup=True)
        return session, will, keep_alive

    def handle(self, session, kind, flags, body):
        if kind == PUBLISH:
            qos, topic = flags >> 1 & 3, body.text()
            if qos > 1:
                raise ProtocolError("QoS 2 is not supported by this test broker")
            if not valid_topic(topic):
                raise ProtocolError(f"cannot publish to topic {topic!r}")
            packet_id = body.u16() if qos else 0
            if qos and packet_id == 0:
                raise ProtocolError("packet id 0")
            payload = body.rest()
            self.log(session.client_id, "published", topic, payload[:60])
            self.publish(topic, payload, qos, bool(flags & 1))
            if qos:
                session.send(packet(PUBACK, 0, packet_id.to_bytes(2, "big")))
        elif kind == PUBACK:
            session.unacked.pop(body.u16(), None)
        elif kind == SUBSCRIBE:
            self.subscribe(session, body)
        elif kind == UNSUBSCRIBE:
            packet_id = body.u16()
            while not body.done():
                session.filters.pop(body.text(), None)
            session.send(packet(UNSUBACK, 0, packet_id.to_bytes(2, "big")))
        elif kind == PINGREQ:
            session.send(packet(PINGRESP, 0, b""))
        else:
            raise ProtocolError(f"unexpected packet type {kind}")

    def subscribe(self, session, body):
        packet_id = body.u16()
        if packet_id == 0 or body.done():
            raise ProtocolError("bad SUBSCRIBE")
        answers, accepted = bytearray(), []
        while not body.done():
            topic_filter, qos = body.text(), body.u8()
            if qos > 2:
                raise ProtocolError("bad QoS in SUBSCRIBE")
            if valid_filter(topic_filter):
                session.filters[topic_filter] = min(qos, 1)
                accepted.append((topic_filter, min(qos, 1)))
                answers.append(min(qos, 1))
            else:
                answers.append(0x80)            # "failure" in a SUBACK
        self.log(session.client_id, "subscribed", accepted)
        session.send(packet(SUBACK, 0, packet_id.to_bytes(2, "big") + answers))
        for topic_filter, granted in accepted:
            for topic, (payload, qos) in list(self.retained.items()):
                if matches(topic_filter, topic):
                    session.deliver(topic, payload, min(qos, granted), True)


async def main():
    parser = argparse.ArgumentParser(description="Small MQTT 3.1.1 broker for tests")
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=1883, help="0 = pick a free port")
    parser.add_argument("--cert", help="server certificate (PEM); turns TLS on")
    parser.add_argument("--key", help="server private key (PEM)")
    parser.add_argument("--ca", help="require client certificates signed by this CA")
    parser.add_argument("--verbose", action="store_true", help="log to stderr")
    options = parser.parse_args()

    tls = None
    if options.cert:
        tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        tls.minimum_version = ssl.TLSVersion.TLSv1_2
        tls.load_cert_chain(options.cert, options.key)
        if options.ca:
            tls.load_verify_locations(options.ca)
            tls.verify_mode = ssl.CERT_REQUIRED
    elif options.key or options.ca:
        parser.error("--key and --ca need --cert")

    broker = Broker(options.verbose)
    loop = asyncio.get_running_loop()
    # Failed handshakes are expected in tests; do not fill the screen with tracebacks.
    loop.set_exception_handler(lambda _, info: broker.log(info.get("exception") or info["message"]))
    stop = asyncio.Event()
    for sig in (signal.SIGINT, signal.SIGTERM):
        loop.add_signal_handler(sig, stop.set)
    server = await asyncio.start_server(broker.serve_client, options.host, options.port, ssl=tls)
    print("PORT", server.sockets[0].getsockname()[1], flush=True)
    await stop.wait()
    server.close()      # connected clients are dropped when the process exits


if __name__ == "__main__":
    asyncio.run(main())
