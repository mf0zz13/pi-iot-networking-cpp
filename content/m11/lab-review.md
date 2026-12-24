# Lab walkthrough: nk/dns.hpp

Finished, or stuck for more than twenty minutes? Then read on. Your version may look different; if `./check.sh 11` passes, with and without `SAN=1`, it is right. The full solution is in `m11-dns/lab/solution/include/nk/dns.hpp`, and `./check.sh 11 solution` runs the tests against it.

## The given frame

```cpp
enum class DnsType : std::uint16_t { A = 1, CNAME = 5, TXT = 16, AAAA = 28 };

struct DnsRecord {
  std::string name;
  std::uint16_t type;   // a plain number: servers may send types that DnsType does not list
  std::uint32_t ttl;    // how many seconds the answer may be cached
  std::string value;    // an address, a name or text; "(N bytes)" for types we do not know
};

struct DnsResponse {
  std::uint16_t id;
  unsigned rcode;       // 0 = no error, 3 = the name does not exist
  bool truncated;       // the full answer did not fit; the answers here may be incomplete
  std::vector<DnsRecord> answers;
};
```

`DnsRecord::type` is a plain number, not a `DnsType`. We choose what we **ask**, so an `enum class` fits there. The server chooses what it **answers**, and that can be any number.

## TODO 1: cutting the name

```cpp
inline Bytes encode_dns_query(std::uint16_t id, std::string_view name, DnsType type) {
  ByteWriter out;
  out.u16(id);
  out.u16(0x0100);                 // flags: only RD, "recursion desired": please find it for me
  out.u16(1).u16(0).u16(0).u16(0); // one question; no answer, authority or additional records

  if (name.ends_with('.')) name.remove_suffix(1);   // "example.com." is the same name
  if (name.size() > 253) throw ParseError("DNS name too long");
  while (true) {
    const std::size_t dot = name.find('.');
    const std::string_view label = name.substr(0, dot);
    // 63 is a hard limit: length bytes from 64 upwards have another meaning (see read_dns_name).
    if (label.empty() || label.size() > 63) throw ParseError("bad label in DNS name");
    out.u8(static_cast<std::uint8_t>(label.size())).text(label);
    if (dot == std::string_view::npos) break;
    name.remove_prefix(dot + 1);
  }
  out.u8(0);                       // the empty label ends the name
  out.u16(static_cast<std::uint16_t>(type));
  out.u16(1);                      // class IN, the internet
  return out.take();
}
```

`name` is a view, so `remove_prefix` moves only the view and copies nothing. In the last round, `find` returns `npos`, and `substr(0, npos)` is everything that is left. The check on the label comes before the cast to `std::uint8_t`. After it, a cast can cut nothing off.

**A wrong version people write:** no check for an empty label.

```text
  FAIL  TODO 1: names that cannot be asked for
        encode_dns_query must throw ParseError for a name
        that is empty
```

An empty label is written as a 0, and a 0 ends the name. The question goes out, for a different name than the one you meant.

## TODO 2 and 3: reading a name

```cpp
inline std::string read_dns_name(ByteView message, ByteReader& reader) {
  std::string name;
  std::size_t wire_size = 1;                  // the final zero byte
  std::size_t chunk_start = reader.position();
  ByteReader elsewhere(message);
  ByteReader* source = &reader;               // moves to `elsewhere` at the first pointer

  while (true) {
    const std::uint8_t length = source->u8();
    if (length == 0) break;

    if ((length & 0xC0) == 0xC0) {
      const std::size_t target = static_cast<std::size_t>(length & 0x3F) << 8 | source->u8();
      // A hostile message can contain pointers that go round in a circle. Honest ones refer to
      // something earlier. Insisting that every jump goes further back means it must end.
      if (target >= chunk_start) throw ParseError("DNS: compression pointer does not go back");
      chunk_start = target;
      elsewhere = ByteReader(message);
      elsewhere.bytes(target);                // skip to the target
      source = &elsewhere;
      continue;
    }
    if (length > 63) throw ParseError("DNS: bad label type");

    wire_size += 1u + length;
    if (wire_size > 255) throw ParseError("DNS: name too long");
    if (!name.empty()) name += '.';
    for (const std::uint8_t c : source->bytes(length)) {
      // Names get printed in logs and terminals, so do not let control characters through.
      // A dot inside a label would look like a label boundary.
      name += (c > 0x20 && c < 0x7F && c != '.') ? static_cast<char>(c) : '?';
    }
  }
  return name.empty() ? "." : name;
}
```

Take the genuine name at offset 68 through it, `davis` and `c0 16`:

| Step | `source` | `chunk_start` | `name` |
|---|---|---|---|
| start | main reader, at 68 | 68 | |
| label | main reader, at 74 | 68 | `davis` |
| pointer to 22: 22 < 68, fine | second reader, at 22 | 22 | `davis` |
| three labels and a 0 | second reader | 22 | `davis.cs.miami.edu` |

The main reader now stands at 76, behind the pointer. That is where the next record begins. Nobody had to put it there, because after the jump nobody touched it any more.

**Wrong version 1:** no check on the target.

```text
  FAIL  the parser did not finish within 5 seconds: it goes
        round in circles.
        Look at the check on compression pointers (TODO 3).
```

Both test programs stop this way. The second one sends such an answer through a real socket.

**Wrong version 2:** jumping with the main reader, `reader = elsewhere;`. The name is right, but the record goes on in the wrong place:

```text
  FAIL  TODO 3: pointers in genuine answers
        after the name at offset 33 the reader stands at 29,
        but the next field is at 35
```

If you see "an A record must have 4 bytes" at the same time, it is the same bug. The type and the length were read from the middle of the question.

**Wrong version 3:** using only the second byte of the pointer. All small messages work, because their targets are below 256. On the first long answer it breaks:

```text
  FAIL  TODO 3: pointers use 14 bits
        name_at(message.view(), 304, 306) was ., expected pi
```

**Wrong version 4:** changing the given test to `(length & 0xC0) != 0`. Then `0x80` counts as a pointer as well:

```text
        read_dns_name returned a name of 1 characters, but must
        throw ParseError: a pointer has BOTH top bits set,
        0x80 has one
```

**A different version that is also right:** comparing the target with the place of the pointer itself, not with the start of the piece. A chain of bare pointers then still ends, because each must lie before the last. A circle that contains a label gets through that comparison, but it grows in every round and is stopped by the limit of 255 bytes. Our version refuses it at once. It does not depend on a second check that somebody might remove one day.

## TODO 4: values

```cpp
inline std::string read_dns_value(ByteView message, ByteReader& reader, std::uint16_t type,
                                  std::size_t length) {
  if (type == static_cast<std::uint16_t>(DnsType::CNAME)) return read_dns_name(message, reader);

  const ByteView data = reader.bytes(length);
  if (type == static_cast<std::uint16_t>(DnsType::A)) {
    if (length != 4) throw ParseError("DNS: an A record must have 4 bytes");
    return Ipv4Addr{ByteReader(data).u32()}.to_string();
  }
  if (type == static_cast<std::uint16_t>(DnsType::AAAA)) {
    if (length != 16) throw ParseError("DNS: an AAAA record must have 16 bytes");
    char text[INET6_ADDRSTRLEN];
    ::inet_ntop(AF_INET6, data.data(), text, sizeof text);
    return text;
  }
  if (type == static_cast<std::uint16_t>(DnsType::TXT)) {
    // Text comes in pieces of at most 255 bytes, each with its length in front. Join them.
    // The owner of the domain can put any bytes in here: be careful where you print it.
    std::string text;
    ByteReader pieces(data);
    while (pieces.remaining() > 0) text += to_text(pieces.bytes(pieces.u8()));
    return text;
  }
  return '(' + std::to_string(length) + " bytes)";
}
```

A CNAME gets the main reader and the whole message, because its name may contain a pointer to anywhere. All other types get only their own bytes in `data`, so they cannot read into the next record.

In the TXT loop, `pieces.u8()` runs first and gives the length, then `pieces.bytes(…)` takes that many. If a piece claims to be longer than the record, `ByteReader` throws.

**A wrong version people write:** no check for exactly 4 bytes in the A record. With 3 bytes, `u32()` throws anyway, and so it looks as if nothing was missing. With 5 it does not:

```text
        parse_dns_response must throw ParseError:
        an A record with 5 bytes
```

## TODO 5 and 6: the whole answer

```cpp
inline DnsResponse parse_dns_response(ByteView message) {
  ByteReader reader(message);
  DnsResponse response{};
  response.id = reader.u16();
  const std::uint16_t flags = reader.u16();
  if ((flags & 0x8000) == 0) throw ParseError("DNS: this is a query, not a response");
  response.truncated = (flags & 0x0200) != 0;
  response.rcode = flags & 0x000F;
  const std::uint16_t questions = reader.u16();
  const std::uint16_t answers = reader.u16();
  reader.u16();   // authority and additional records come after the answers: not needed
  reader.u16();

  for (unsigned i = 0; i < questions; ++i) {   // the server repeats our question: skip it
    detail::read_dns_name(message, reader);
    reader.u32();
  }

  // The counts come from the network. They only limit the loop; memory is not reserved from
  // them, and a count that is too high ends in a ParseError when the data runs out.
  for (unsigned i = 0; i < answers; ++i) {
    // A truncated message may simply stop between two records.
    if (response.truncated && reader.remaining() == 0) break;
    DnsRecord record;
    record.name = detail::read_dns_name(message, reader);
    record.type = reader.u16();
    reader.u16();   // class
    record.ttl = reader.u32();
    const std::size_t length = reader.u16();
    const std::size_t start = reader.position();
    record.value = detail::read_dns_value(message, reader, record.type, length);
    if (reader.position() - start != length) throw ParseError("DNS: wrong record length");
    response.answers.push_back(std::move(record));
  }
  return response;
}
```

The rcode needs its mask. **Wrong:** `flags & 0x00FF`. That takes the RA bit along, and `rcode` is 128 for a perfect answer. Your program then reports an error on every success.

The last check in the loop is the one people leave out. A CNAME reads names until they end, and does not look at the length. If the two disagree, the message contradicts itself, and we refuse it.

Look at what is **not** there: no `reserve(answers)`. The number comes from a stranger. In the loop, 65535 promised records cost nothing, because the data runs out first.

The test that damages an answer 20,000 times has a simple question: does anything happen other than a result or a `ParseError`? Under `SAN=1` it would report every read outside the message. There is no such read, because every byte goes through `ByteReader::bytes`, where the check is.

## TODO 7: is it for us?

```cpp
inline bool answers_dns_query(ByteView query, ByteView reply) {
  const auto lower = [](int c) { return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c; };
  const auto same = [&](std::uint8_t a, std::uint8_t b) { return lower(a) == lower(b); };
  if (reply.size() < query.size()) return false;
  const ByteView question = query.subspan(dns_header_size);
  return reply[0] == query[0] && reply[1] == query[1] &&
         std::equal(question.begin(), question.end(), reply.begin() + dns_header_size, same);
}
```

The size comes first. Everything after it relies on the reply being at least as long as the query. A datagram can have zero bytes, and `reply[0]` would then read outside.

**A wrong version people write:** `(a | 0x20) == (b | 0x20)`. It is a well-known trick, and for letters it is right. For other bytes it is not: `-` is `0x2D`, and `0x0D` becomes the same value. A test tries exactly this pair. In a check that is supposed to keep out forgeries, "almost equal" is not good enough.

## TODO 8: waiting

```cpp
inline std::optional<DnsResponse> dns_lookup(const std::string& server, const std::string& name,
                                             DnsType type, std::chrono::milliseconds timeout,
                                             std::uint16_t server_port = 53) {
  using Clock = std::chrono::steady_clock;
  const auto addresses = resolve(server, server_port, SOCK_DGRAM);
  const auto address = std::find_if(addresses.begin(), addresses.end(),
                                    [](const SocketAddress& a) { return a.family() == AF_INET; });
  if (address == addresses.end()) throw std::runtime_error("no IPv4 address for DNS server " + server);

  // The id must be hard to guess, or an attacker could send a false answer in advance.
  const auto id = static_cast<std::uint16_t>(std::random_device{}());
  const Bytes query = encode_dns_query(id, name, type);
  const UniqueFd fd = udp_socket();
  udp_send(fd.get(), *address, query);

  // Strangers and late answers to earlier questions are ignored, and do not extend the wait.
  const Clock::time_point deadline = Clock::now() + timeout;
  while (Clock::now() < deadline) {
    const auto left = std::chrono::ceil<std::chrono::milliseconds>(deadline - Clock::now());
    const auto reply = udp_receive(fd.get(), left);
    if (!reply) break;
    if (reply->from.to_string() != address->to_string()) continue;
    if (!detail::answers_dns_query(query, reply->data)) continue;
    return parse_dns_response(reply->data);
  }
  return std::nullopt;
}
```

The first lines were given. `resolve` can return several addresses. `std::find_if`, from `<algorithm>`, looks for the first one for which the lambda says true, and returns the end if there is none. Our UDP sockets speak IPv4 only, so we need an `AF_INET` address.

The socket is never bound, so the kernel chooses a port when the question is sent. A new call gets a new socket and a new port. `fd` is a `UniqueFd`, so the socket is closed on every way out, also when `parse_dns_response` throws.

`continue` for a false answer, `break` for silence, `return` for the right one: three outcomes, three words.

**Wrong version 1:** no check of the sender.

```text
  FAIL  TODO 8: false answers are skipped, the right one ...
        first_value(response) was 6.6.6.6, expected 10.0.0.2
```

`6.6.6.6` is the stranger's address. Your device would now connect to it.

**Wrong version 2:** `while (true)`, and `udp_receive(fd.get(), timeout)` in every round.

```text
        asked to wait 300 ms at most, but it took more than 2 s
        while junk kept arriving
```

**Wrong version 3:** the condition in the `while` line is right, but `udp_receive` still gets the whole `timeout`. It cannot hang for ever, so it is easy to miss. But junk that comes shortly before the end starts one more full wait:

```text
        asked to wait 1 s at most, but junk after 0.7 s started a
        new full wait. Give udp_receive only the time that is left
```

## The design of net_light

Three decisions in this small program are worth a look.

- **It asks a server outside the house.** A router answers from its cache for as long as the TTL allows. A green LED would then only mean "the router is alive", which `link_lights` from module 06 already told you.
- **"No such name" is green.** We do not ask because we want the address. We ask because we want to know whether anybody out there answers.
- **It asks three times.** One lost datagram is normal and should not make a red light flash. Without a route, though, `udp_send` fails at once with "Network is unreachable", and further tries make no sense.

> **Pi 4B limit:** The Pi has no screen, and one lamp must be enough for a verdict. So the program collects doubt first, for three tries, and only then changes a colour. A lamp that flickers with every lost datagram is a lamp that nobody looks at any more.

## Where this goes next

- **Module 14** needs a rule for "ask again, but not too often". Here it was three tries in a row.
- **Modules 16 and 17** connect to servers by name. They use `resolve` from module 07, which does the same as your code, and also reads `/etc/hosts` and asks more than one server. You now know what it does while it blocks.
- **Module 18** reads whole frames from the network. The method is the one you used here: a `ByteReader`, a check on every length, and `ParseError` for the rest.

Most of all, you have written a parser that a stranger may talk to. Every protocol from here on needs the same care.
