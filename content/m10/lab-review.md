# Lab walkthrough: find your devices

If `./check.sh 10` passes with and without `SAN=1`, your version does what the tests ask, and it may look quite different from ours. That is a checkpoint and not a proof, because the tests cannot see everything. Look at these points in `nk/udp.hpp` yourself. We took each one out of our solution, and all tests still passed:

- TODO 1 and 2: the error text is made before the call.
- TODO 2: `sendto` is repeated after `EINTR`, and it has the flag `MSG_NOSIGNAL`.
- TODO 3: `recvfrom` has the flag `MSG_DONTWAIT`, and after `EINTR` or `EAGAIN` you go back to the top of the loop.
- TODO 3: any error of `poll` other than `EINTR` is thrown.

The full reference solution is in `m10-udp-discovery/lab/solution/`. We go through it TODO by TODO.

## The given parts of udp.hpp

```cpp
inline UniqueFd udp_socket() {
  UniqueFd fd(::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0));
  if (!fd) throw_errno("socket");
  return fd;
}
```

One line of work, and `SOCK_CLOEXEC` as always. `enable_broadcast` is the `setsockopt` call from lesson 5. Discovery does not use it, but a later project might.

## TODO 1: udp_bind

```cpp
// A socket that receives on a fixed port. There is no listen() or accept(): UDP has no
// connections, so one socket receives from everybody. To receive multicast or broadcast,
// bind to "0.0.0.0".
// No SO_REUSEADDR here: UDP has no TIME_WAIT, and on Linux the option would let a second
// program take over the port without an error.
inline UniqueFd udp_bind(std::uint16_t port, const std::string& bind_address = "127.0.0.1") {
  const SocketAddress address = resolve(bind_address, port, SOCK_DGRAM).front();
  const std::string what = "bind " + address.to_string();   // before the call: it may change errno
  UniqueFd fd = udp_socket();
  if (::bind(fd.get(), address.data(), address.length) < 0) throw_errno(what);
  return fd;
}
```

It is `tcp_listen` without the listening, and without `SO_REUSEADDR`. In module 08 you needed that option because of TIME_WAIT. UDP has no connections, so nothing stays behind when a program ends.

The text of the error is ready before `bind` is called. `throw_errno("bind " + address.to_string())` looks shorter, but C++ makes the text before `throw_errno` can read `errno`, and `to_string()` calls the system library. If that changes `errno`, a port that is taken is reported with some other reason. We put this to the test with a replacement for the library function `getnameinfo` that works and also changes `errno`: the short version then reported "Inappropriate ioctl for device".

**A wrong version people write:** the option is copied from module 08 out of habit. You saw the result in lesson 1: two UDP programs that both set it can bind the same port, neither gets an error, and the newer one takes everything that is sent to that address. The test binds a port twice and expects an exception:

```text
  FAIL  TODO 1: a port that is taken is an error, and the message names it
        expected a system_error that contains the port 36721, got:
        (no exception: did you set SO_REUSEADDR, or not check bind?)
```

## TODO 2: udp_send

```cpp
// Sends one datagram. It goes out whole or not at all, so no loop for the rest is needed.
// Success only means that it left this program; it can still be lost on the way.
inline void udp_send(int fd, const SocketAddress& to, ByteView data) {
  const std::string what = "send to " + to.to_string();   // before the call: it may change errno
  while (::sendto(fd, data.data(), data.size(), MSG_NOSIGNAL, to.data(), to.length) < 0) {
    if (errno != EINTR) throw_errno(what);
  }
}
```

The loop repeats after `EINTR` only. It does not continue after a partial send, because there is none. `MSG_NOSIGNAL` is a habit from module 07. It has nothing to prevent here, and it does not notice a missing listener either.

**A wrong version:** `send_all` from module 07, rebuilt with `sendto`, with a `while (!data.empty())` around it. It works, except for one message: an empty one is never sent. The test with three messages, the second of them empty, finds that.

## TODO 3: udp_receive

```cpp
struct Datagram {
  Bytes data;           // may be empty: a datagram without content is legal
  SocketAddress from;
};

// Waits for one datagram, at most `timeout`. Returns nullopt when none came.
// One datagram is read per call; if it is longer than max_size, the kernel drops the rest.
// poll() counts milliseconds in an int, so a timeout above INT_MAX ms (24 days) is refused.
inline std::optional<Datagram> udp_receive(int fd, std::chrono::milliseconds timeout,
                                           std::size_t max_size = 2048) {
  if (timeout.count() > INT_MAX) throw std::invalid_argument("udp_receive: timeout too long");
  using Clock = std::chrono::steady_clock;
  // A fixed end time, so that interruptions cannot make the total wait longer.
  const Clock::time_point deadline = Clock::now() + timeout;
  while (true) {
    const auto left = std::chrono::ceil<std::chrono::milliseconds>(deadline - Clock::now());
    pollfd waiter{fd, POLLIN, 0};
    const int ready = ::poll(&waiter, 1, static_cast<int>(std::max<std::int64_t>(left.count(), 0)));
    if (ready == 0) return std::nullopt;
    if (ready < 0) {
      if (errno == EINTR) continue;
      throw_errno("poll");
    }

    Datagram result;
    result.data.resize(max_size);
    result.from.length = sizeof result.from.storage;
    // MSG_DONTWAIT: poll() can report a datagram that the kernel then discards because its
    // checksum is wrong. A normal recvfrom() would now block for longer than `timeout`.
    const ssize_t received =
        ::recvfrom(fd, result.data.data(), result.data.size(), MSG_DONTWAIT,
                   reinterpret_cast<sockaddr*>(&result.from.storage), &result.from.length);
    if (received >= 0) {
      result.data.resize(static_cast<std::size_t>(received));
      return result;
    }
    if (errno != EINTR && errno != EAGAIN) throw_errno("recvfrom");
  }
}
```

Read it as three steps in a loop: how much time is left, is something there, take it.

- **The first line** is given. `poll` takes an `int`. A count that does not fit would be cut down to some other number, perhaps 1 ms, and we would report silence far too early. An error is better than a wrong wait.
- **One deadline.** It is calculated before the loop. Every way back to the top of the loop finds less time than before.
- **`std::max(…, 0)`** has two jobs. A negative value would make `poll` wait for ever. And with a timeout of 0, `poll` still looks once, so a datagram that is already waiting is returned.
- **`received >= 0`**, not `> 0`. An empty datagram is a result.
- **`MSG_DONTWAIT`** guards against the rare case from lesson 4. `poll` reports a datagram, the kernel then finds it damaged and throws it away. A plain `recvfrom` would now wait without a limit. This way we get `EAGAIN` and go round again. No test can produce this, so if you left it out, you still pass. Put it in.

**Wrong version 1:** the full timeout in every round.

```cpp
    const int ready = ::poll(&waiter, 1, static_cast<int>(std::max<std::int64_t>(timeout.count(), 0)));
```

It passes ten of eleven tests. (Without the `max` it does worse: the test with a timeout of -5 ms waits for ever, and the program stops itself after 25 seconds.) In the eleventh, signals arrive every 20 ms, and each one starts the wait again:

```text
  FAIL  TODO 3: signals neither end the wait nor make it longer
        test_udp.cpp:136: expected waited < 1200ms
```

**Wrong version 2:** `if (received > 0)`. The message is odd:

```text
  FAIL  TODO 3: three messages stay three messages, and an empty one ...
        unexpected exception: recvfrom: Message too long
```

"Message too long" for an empty message? The call did not fail, so it did not set `errno`. What you see is an old reason from an earlier test. Module 01 warned you: `errno` means something only after a failure.

## TODO 4: join_multicast

```cpp
// Subscribes the socket to a multicast group (224.0.0.0 to 239.255.255.255). `iface_addr` is
// our own address on the interface to use; "0.0.0.0" lets the kernel choose. A Pi has two
// interfaces, so what this socket sends to groups also goes out through the same one.
inline void join_multicast(int fd, const std::string& group, const std::string& iface_addr = "0.0.0.0") {
  const auto group_ip = Ipv4Addr::parse(group);
  const auto iface_ip = Ipv4Addr::parse(iface_addr);
  if (!group_ip || !iface_ip) throw std::invalid_argument("join_multicast: not an IPv4 address");

  ip_mreq request{};
  request.imr_multiaddr.s_addr = htonl(group_ip->value);
  request.imr_interface.s_addr = htonl(iface_ip->value);
  if (::setsockopt(fd, IPPROTO_IP, IP_ADD_MEMBERSHIP, &request, sizeof request) < 0) {
    throw_errno("join multicast group " + group);
  }
  if (::setsockopt(fd, IPPROTO_IP, IP_MULTICAST_IF, &request.imr_interface,
                   sizeof request.imr_interface) < 0) {
    throw_errno("IP_MULTICAST_IF");
  }
}
```

Two options, two directions. `IP_ADD_MEMBERSHIP` is for receiving, `IP_MULTICAST_IF` for sending.

**A wrong version:** only the first one. On a Pi with a single active interface you never notice. With cable and Wi-Fi, the program listens on one and asks on the other. In the test, the datagram does not reach the loopback interface:

```text
        udp_receive returned nullopt, but a datagram to the group was waiting
```

> **Pi 4B limit:** This is the function where the board's two interfaces matter. We decided that joining and sending always use the same one. The price: a device with cable **and** Wi-Fi in two different networks can be found in only one of them per socket.

## TODO 5: encode_discovery

```cpp
inline nk::Bytes encode_discovery(const DiscoveryMessage& message) {
  nk::ByteWriter writer;
  writer.u16(discovery_magic)
      .u8(discovery_version)
      .u8(static_cast<std::uint8_t>(message.kind))
      .u32(message.id);
  if (message.kind != DiscoveryKind::Question) {
    // A bad name here comes from our own program and not from the network, so no ParseError.
    if (!valid_name(message.name)) throw std::invalid_argument("not a device name: " + message.name);
    writer.u16(message.service_port)
        .u8(static_cast<std::uint8_t>(message.name.size()))
        .text(message.name);
  }
  return writer.take();
}
```

There is no total length in the format. In SNP you needed it, because a stream has no end marks. Here the datagram has a size. The name still has a length of its own, so that a later version could put another field behind it.

The bad name is an `std::invalid_argument`, for the same reason that `encode_frame` throws `std::length_error`: the mistake is ours.

## TODO 6: parse_discovery

```cpp
// Takes exactly one datagram. Throws ParseError for anything that is not in the format.
inline DiscoveryMessage parse_discovery(nk::ByteView datagram) {
  nk::ByteReader reader(datagram);
  if (reader.u16() != discovery_magic) throw nk::ParseError("discovery: bad magic");
  if (reader.u8() != discovery_version) throw nk::ParseError("discovery: unknown version");
  const std::uint8_t kind = reader.u8();
  if (kind < 1 || kind > 3) throw nk::ParseError("discovery: unknown kind");

  DiscoveryMessage message{static_cast<DiscoveryKind>(kind), reader.u32(), 0, ""};
  if (message.kind != DiscoveryKind::Question) {
    message.service_port = reader.u16();
    message.name = nk::to_text(reader.bytes(reader.u8()));
    if (!valid_name(message.name)) throw nk::ParseError("discovery: bad name");
  }
  // The datagram is the message, so nothing may be left over.
  if (reader.remaining() != 0) throw nk::ParseError("discovery: too long");
  return message;
}
```

There is no "need more" as in `FrameDecoder`. A datagram that is too short will never get longer, so there are only two results: a message or a `ParseError`.

`valid_name` is more important than it looks. The name comes from a stranger and ends up on your screen. The byte 0x1B starts a command for the terminal: change the colour, clear the screen, move the cursor. A name that contains it could make your finder show something that is not there.

**A wrong version:** the last check is missing. Everything works, and one test complains:

```text
        parse_discovery must throw ParseError: one byte too many after a question
0000  4e 44 01 01 00 00 01 02  00                       |ND.......|
```

Why be so strict? If you accept extra bytes today, somebody will send them, and you can never give them a meaning. A new format needs a new version number.

## TODO 7: answer_to

```cpp
// What does a responder send back? nullopt = nothing. Never throws because of the datagram:
// a stranger's rubbish must not stop the device.
inline std::optional<nk::Bytes> answer_to(nk::ByteView datagram, const std::string& name,
                                          std::uint16_t service_port) {
  try {
    const DiscoveryMessage question = parse_discovery(datagram);
    if (question.kind != DiscoveryKind::Question) return std::nullopt;
    return encode_discovery({DiscoveryKind::Answer, question.id, service_port, name});
  } catch (const nk::ParseError&) {
    return std::nullopt;
  }
}
```

Two ways to be silent, and one to answer.

**A wrong version:** no check of the kind, so that an Answer is answered as well. Picture two devices on the network. One datagram with a false sender address makes the first one answer the second. The second answers the answer, and so on. The two talk until somebody pulls the plug. The rule "never answer an answer" is in most UDP protocols for this reason.

## TODO 8: find_devices

```cpp
// Asks "who is there?" `rounds` times and collects answers for `wait` after each question.
// We cannot know how many devices exist, so every round is played to its end.
inline std::vector<FoundDevice> find_devices(int fd, const nk::SocketAddress& to, std::uint32_t id,
                                             int rounds = 3,
                                             std::chrono::milliseconds wait = std::chrono::milliseconds(300)) {
  using Clock = std::chrono::steady_clock;
  std::vector<FoundDevice> found;
  const auto known = [&found](const nk::SocketAddress& service) {
    for (const FoundDevice& device : found) {
      if (device.service.to_string() == service.to_string()) return true;
    }
    return false;
  };

  // The id stays the same in all rounds, so a slow answer to round 1 still counts in round 2.
  const nk::Bytes question = encode_discovery({DiscoveryKind::Question, id});
  for (int round = 0; round < rounds; ++round) {
    nk::udp_send(fd, to, question);
    const Clock::time_point deadline = Clock::now() + wait;
    while (true) {
      const auto left = std::chrono::ceil<std::chrono::milliseconds>(deadline - Clock::now());
      if (left.count() <= 0) break;   // without this, a flood of datagrams keeps us here for ever
      const auto datagram = nk::udp_receive(fd, left);
      if (!datagram) break;
      try {
        const DiscoveryMessage message = parse_discovery(datagram->data);
        if (message.kind != DiscoveryKind::Answer || message.id != id) continue;
        const nk::SocketAddress service = with_port(datagram->from, message.service_port);
        if (!known(service) && found.size() < max_devices) {
          found.push_back({message.name, service});
        }
      } catch (const nk::ParseError&) {
        // Somebody else's datagram, or a damaged one. Go on listening.
      }
    }
  }
  return found;
}
```

It looks like a lot, but you know every part. The outer loop asks again (lesson 4). The inner loop collects until the end time. The `try` surrounds one datagram.

Two decisions are easy to miss. `known` compares the service address and not the name: two Pis that are both called `sentinel` are two devices. And nothing here looks at a service port of 0. Rule 6 says that such a device is listed too, so it appears as `192.168.1.50:0`. Whoever wants to connect has to check the port first.

**Wrong version 1:** return after the first answer. It finds your one Pi, and later only one of your two. The test sends two different services and expects both.

**Wrong version 2:** the inner loop has no check of the time and passes `wait` to `udp_receive`. Each datagram that comes in buys another full wait. The test sends rubbish every millisecond:

```text
  FAIL  TODO 8: a flood of datagrams cannot hold the finder
        2 rounds of 100 ms took more than 2 s. Use one end time per round, ...
```

There is a half-right version, and it is harder to notice. The check of the time is there, but `udp_receive` still gets `wait` instead of `left`. A flood ends on time now. A single datagram near the end of the round does not, because the wait after it is a full one:

```text
  FAIL  TODO 8: one late datagram does not make the round longer
        a round of 1000 ms took 1805 ms, because rubbish arrived after 800 ms. ...
```

**Wrong version 3:** a new id in every round. It works in a fast network. In a slow one, the answer to round 1 arrives in round 2 and is thrown away because its id is "wrong". `asks once per round, with the same id every time` catches it.

## See it work

The simulated Pi and a laptop in the practice network. First the finder, then what the responder said:

```text
laptop$ ./build/m10/lab_finder
sentinel  192.168.1.50:7009
1 found
```

```text
sentinel answers on port 7011
[yellow] ON
[yellow] off
announced sentinel
[green] ON
answered 192.168.1.23:37103
answered 192.168.1.23:37103
answered 192.168.1.23:37103
```

Three questions, three answers, one device. Then through `lossy_relay` with 40 % loss:

```text
  -> sent twice
  <- dropped
  <- dropped
  -> passed on
  <- passed on
  -> dropped
```

The first question reached the responder twice, and both answers were lost. The second round got through. The third question was lost, and it did not matter. The finder printed `1 found`.

## Where this goes next

- `nk/udp.hpp` is finished. Module 11 uses `udp_send` and `udp_receive` to ask a DNS server. A DNS question is one datagram, and its answer carries the id of the question. You know the pattern.
- `lab_responder` alternates: listen for 100 ms, then look at the button. A press can therefore wait for 100 ms, and the program wakes up ten times a second for nothing. Module 13 waits for both at once.
- Announcing three times and asking three times are both guesses about the network. In module 14 you learn a better way to space out repeats.
- Sentinel, the device you build in module 22, will answer "who is there?" with this code.
