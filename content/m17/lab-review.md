# Lab walkthrough: the MQTT client

If `./check.sh 17` passes with and without `SAN=1`, your version is right. Compare the decisions, not the spelling. The complete solution is in `m17-mqtt/lab/solution/include/nk/mqtt.hpp`. We go through it in TODO order. The failures shown below are real: each wrong version was compiled and tested.

## TODO 1: encode_remaining_length

```cpp
inline Bytes encode_remaining_length(std::size_t length) {
  detail::check(length <= detail::kMaxMqttLength, "packet is too long");
  Bytes out;
  do {
    std::uint8_t byte = length % 128;
    length /= 128;
    if (length > 0) byte |= 0x80;
    out.push_back(byte);
  } while (length > 0);
  return out;
}
```

The order inside the loop matters. We divide first, and then ask whether something is left. Only then do we know whether "more follows" is true for this byte.

**A wrong version people write:** `while (length > 0)` at the top. It is right for every length except one:

```text
  FAIL  TODO 1: lengths that fit into one byte
        length 0 is wrong from byte 0 on
        got:      (nothing)
        expected: 00
```

PINGREQ and DISCONNECT have the length 0. With this bug your client would send a lone `c0`, and the broker would take the next packet's first byte for the length.

## TODO 2: encode_connect

The checks were given. Here is the rest:

```cpp
  std::uint8_t flags = 0;
  if (options.clean_session) flags |= 0x02;
  if (const auto& will = options.will) {
    detail::check(detail::valid_topic(will->topic), "bad will topic");
    detail::check(will->qos == 0 || will->qos == 1, "QoS must be 0 or 1");
    flags |= 0x04;
    if (will->qos == 1) flags |= 0x08;
    if (will->retain) flags |= 0x20;
  }
  if (has_password) flags |= 0x40;
  if (has_user) flags |= 0x80;

  ByteWriter body;
  detail::add_field(body, as_bytes("MQTT"));
  body.u8(4).u8(flags);   // 4 is the code for version 3.1.1
  body.u16(static_cast<std::uint16_t>(options.keep_alive.count()));
  detail::add_field(body, as_bytes(options.client_id));
  // The broker finds out from the flags which of these fields are there.
  if (options.will) {
    detail::add_field(body, as_bytes(options.will->topic));
    detail::add_field(body, options.will->payload);
  }
  if (has_user) detail::add_field(body, as_bytes(options.username));
  if (has_password) detail::add_field(body, as_bytes(options.password));
  return detail::mqtt_packet(mqtt_type::Connect, 0, body.view());
```

The function has two halves: what we announce, and what we deliver. Both use the same conditions, `options.will`, `has_user` and `has_password`. If they ever disagree, the broker reads a password as a topic.

**A wrong version people write:** the fields in the order in which they appear in the struct, user name before the will.

```text
        CONNECT is wrong from byte 17 on
        got:      … 61 00 01 75 00 01 77 00 01 78 00 01 70
        expected: … 61 00 01 77 00 01 78 00 01 75 00 01 70
```

Every field has the same form, so nothing looks broken. The broker would log you in as the user `x`. Bytes on paper are the only reliable judge here, and that is why the tests compare complete packets.

## TODO 3 and 4: PUBLISH and SUBSCRIBE

```cpp
  std::uint8_t flags = 0;
  if (message.retain) flags |= 0x01;
  if (message.qos == 1) flags |= 0x02;
  ByteWriter body;
  detail::add_field(body, as_bytes(message.topic));
  if (message.qos == 1) body.u16(packet_id);
  body.bytes(message.payload);   // no length: it is all that remains of the packet
  return detail::mqtt_packet(mqtt_type::Publish, flags, body.view());
```

```cpp
  ByteWriter body;
  body.u16(id);
  detail::add_field(body, as_bytes(filter));
  body.u8(static_cast<std::uint8_t>(qos));
  return detail::mqtt_packet(mqtt_type::Subscribe, 0x02, body.view());   // the standard fixes 0x02
```

**A wrong version people write:** the packet id in every PUBLISH. The receiver of a QoS 0 message does not expect one, so it becomes the first two bytes of the payload. Your temperature would arrive as two unprintable characters followed by `21.5`. The test shows it as `30 07 … 00 09 68 69` instead of `30 05 … 68 69`.

## TODO 5: the decoder

```cpp
    if (in.remaining() < 2) return std::nullopt;
    const std::uint8_t first = in.u8();
    std::size_t length = 0;
    for (int shift = 0;; shift += 7) {
      // Without this limit a hostile peer could send "more follows" for ever, and shift past
      // the end of the integer.
      if (shift > 21) throw ParseError("MQTT: length has more than 4 bytes");
      if (in.remaining() == 0) return std::nullopt;
      const std::uint8_t byte = in.u8();
      length |= static_cast<std::size_t>(byte & 0x7F) << shift;
      if ((byte & 0x80) == 0) break;
    }
    // Decide this before the body arrives, not after we have stored it.
    if (length > detail::kMaxMqttIncoming) throw ParseError("MQTT: packet is too big");
    MqttPacket packet{static_cast<std::uint8_t>(first >> 4),
                      static_cast<std::uint8_t>(first & 0x0F), {}};
    check_header(packet);
    if (in.remaining() < length) return std::nullopt;
    const ByteView body = in.bytes(length);
    packet.body.assign(body.begin(), body.end());
    position_ += in.position();
    return packet;
```

It is module 09's decoder with an elastic header. There are three places where we return `nullopt`, and none of them has touched `position_`. So the next call starts at the same packet again, with more bytes behind it. Reading the header twice costs next to nothing, and saves us from remembering "I was in the middle of the length".

**Wrong version 1:** `position_ += length`. The header is forgotten, so the next packet begins two bytes too early:

```text
  FAIL  TODO 5: one whole packet
        unexpected exception: MQTT: unknown packet type
```

**Wrong version 2:** the size limit stands behind the check for the complete body. All good packets work. But a peer that announces 256 MB is taken at its word, and the Pi collects bytes until the memory is full:

```text
        next() accepted 30 81 80 40 but should throw ParseError:
        one byte more than 1 MiB
```

## TODO 6: topic_matches

```cpp
  while (true) {
    const std::size_t filter_end = std::min(filter.find('/'), filter.size());
    const std::size_t topic_end = std::min(topic.find('/'), topic.size());
    const std::string_view level = filter.substr(0, filter_end);
    if (level == "#") return true;
    if (level != "+" && level != topic.substr(0, topic_end)) return false;

    const bool filter_done = filter_end == filter.size();
    const bool topic_done = topic_end == topic.size();
    if (filter_done) return topic_done;
    filter.remove_prefix(filter_end + 1);
    if (topic_done) return filter == "#";   // "a/#" also matches "a"
    topic.remove_prefix(topic_end + 1);
  }
```

Each round compares one level. Then we ask who is finished. Follow `a/#` and `a`: the level `a` is equal, the filter goes on, the topic has ended. What is left of the filter is `#`, so the answer is yes.

**A wrong version people write:** `if (filter_done) return true;`. All levels matched so far, so it must be fine? The test says `filter "a" and topic "a/b" should NOT match`. This is the prefix trap from lesson 1, one level higher up.

## TODO 7: messages and receipts

```cpp
      case mqtt_type::Publish: {
        const auto [message, id] = parse_publish(packet);
        // A copy, because the handler may replace itself with on_message().
        if (const Handler handler = on_message_) handler(message);
        // Confirm only after the handler has done its work. If we crash in between, the broker
        // sends the message again: "at least once".
        if (message.qos == 1 && connected_) write(encode_puback(id));
        break;
      }
      case mqtt_type::Puback: {
        const std::uint16_t id = in.u16();
        if (unacked_.erase(id) == 0) break;   // not ours, or confirmed twice: harmless
        if (const auto handler = on_ack_) handler(id);
        break;
      }
```

If the handler throws, the exception leaves `handle` and the PUBACK line is never reached. We get "no receipt for failed work" without writing anything for it. (The comment speaks of brokers that keep a session for us. With our clean session, the broker forgets the message instead. Either way, it never gets a false receipt.)

The question about `connected_` is there for handlers that call `disconnect()`. After that there is no stream to write to.

**Wrong version 1:** the PUBACK first. Three tests object, the first one in plain words:

```text
        the PUBACK was already sent while the handler was still
        working
```

**Wrong version 2:** `on_ack_` is called for every PUBACK, known or not. `calls was 2, expected 1`. In module 20 this callback deletes a reading from the SD card. A callback too many deletes a reading that nobody has received.

## TODO 8: tick

```cpp
    if (ping_sent_) {
      // Perhaps the answer is already here, behind other messages, and we are the ones who are
      // late. Read everything before we blame the broker.
      while (ping_sent_ && connected_ && readable(Clock::now())) process_readable();
      if (ping_sent_ && connected_) throw std::runtime_error("MQTT: broker stopped answering");
      return;
    }
    write(encode_pingreq());
    ping_sent_ = last_sent_;
```

The question "is it time?" was given, in `next_tick()`. It takes `std::min(last_sent_, last_received_)`, the older of the two times, and adds half the keep-alive time. That is why a device that only sends still pings.

`readable(Clock::now())` has a deadline that is already over, so it looks and does not wait. The loop asks `ping_sent_` each time, because `process_readable` clears it when the PINGRESP goes by. It asks `connected_`, because one of the messages in front might make a handler disconnect.

**A wrong version people write:** `if (ping_sent_) throw …` without reading first. On your desk it works for weeks. Then the I2C bus hangs for a while, and the device drops a perfectly good connection:

```text
        tick() gave up (MQTT: broker stopped answering) although the
        PINGRESP had already arrived. Read what is waiting first.
```

## On the bench: what you should have seen

- **Ctrl-C:** the device publishes `offline` itself and sends DISCONNECT. The broker drops the will.
- **`pkill -KILL`:** the program cannot react. The kernel closes the socket, and `offline` is the will.
- **Broker restarted:** `MQTT: broker closed the connection`, then a few attempts with growing delays.
- **Broker frozen:** the kernel still accepts bytes, so nothing fails at first. In our run the device sent readings for another 30 seconds and then printed `MQTT: broker stopped answering`. That is one keep-alive time after the last answer. Without TODO 8 it would have gone on much longer.

Did you notice what happens to the readings of those 30 seconds? They were published, never confirmed, and are gone. `unacked()` knew about them, but the client was thrown away. This is the most important gap left in our device.

## Where this header goes next

- **Module 20** closes that gap. Every reading goes into a file first, and `on_ack` says when it may leave.
- **Module 22** puts `MqttClient` into the event loop of Sentinel, with `process_readable()` for the socket and `tick()` on a timer. `mqtt_device.cpp` is a small preview.
- **Module 23** uses `sentinel/+/status` to watch several devices, with a broker outside your home.

The topic table from lesson 5 does not change on the way. You have an internet device now, in the literal sense: it speaks a standard protocol, encrypted, and proves who it is. In module 18 you go below all of this and look at the packets that carry it.
