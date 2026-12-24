# Lab walkthrough: nk/address.hpp and nk/tcp.hpp

Compare your version with this one, TODO by TODO. Different code that passes the tests is fine. What counts is the reasoning. The complete files are in `m07-tcp-clients/lab/solution/include/nk/`.

## TODO 1 and 2: an address that can describe itself

```cpp
struct SocketAddress {
  sockaddr_storage storage{};
  socklen_t length = 0;

  const sockaddr* data() const { return reinterpret_cast<const sockaddr*>(&storage); }
  int family() const { return storage.ss_family; }

  // ntohs: the port sits in the struct in network byte order.
  std::uint16_t port() const {
    if (family() == AF_INET) return ntohs(reinterpret_cast<const sockaddr_in*>(&storage)->sin_port);
    if (family() == AF_INET6) return ntohs(reinterpret_cast<const sockaddr_in6*>(&storage)->sin6_port);
    return 0;
  }

  // "192.168.1.10:8080" or "[fe80::1%eth0]:8080". The brackets keep the port apart from the
  // colons of the IPv6 address.
  std::string to_string() const {
    char host[NI_MAXHOST];
    // NI_NUMERICHOST: print the number, do not go and ask DNS for a name.
    if (::getnameinfo(data(), length, host, sizeof host, nullptr, 0, NI_NUMERICHOST) != 0) {
      return "(unknown address)";
    }
    const std::string text = family() == AF_INET6 ? '[' + std::string(host) + ']' : host;
    return text + ':' + std::to_string(port());
  }
};
```

The struct is `sockaddr_storage` plus a length, the pair from lesson 2. `data()` gives the general `sockaddr*` that every socket call wants, so the cast exists in one place only.

`port()` checks the family before it looks at the memory. In both structs the port sits at the same position, so reading an IPv6 address as `sockaddr_in` would even work, by luck. Code that is right by luck breaks when somebody copies the idea to the address field, which is *not* at the same position.

**A common wrong version** leaves out `ntohs`. The test says it directly:

```text
FAIL  TODO 1: port() of an IPv4 address (34835 instead of 5000 means: byte order)
      test_address.cpp:29: ipv4("192.168.1.20", 5000).port() was 34835, expected 5000
```

`to_string` leaves the work to `getnameinfo`, which knows both families. `NI_NUMERICHOST` matters more than it seems. Without it, printing an address in a log line could ask a DNS server for the name and block your device for seconds.

## TODO 3 and 4: resolve

```cpp
// Looks up `host` (a name or a numeric address). One name can have several addresses, for
// example an IPv6 and an IPv4 one: try them in order. `socktype` is SOCK_STREAM or SOCK_DGRAM.
// This call can block for several seconds while it waits for a DNS server.
inline std::vector<SocketAddress> resolve(const std::string& host, std::uint16_t port, int socktype) {
  addrinfo hints{};
  hints.ai_family = AF_UNSPEC;       // IPv4 and IPv6 are both welcome
  hints.ai_socktype = socktype;
  hints.ai_flags = AI_NUMERICSERV;   // the port is already a number

  addrinfo* raw = nullptr;
  const int code = ::getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &raw);
  if (code == EAI_SYSTEM) throw_errno("resolve " + host);
  // getaddrinfo has its own error codes and does not use errno for them.
  if (code != 0) throw std::runtime_error("resolve " + host + ": " + ::gai_strerror(code));
  const std::unique_ptr<addrinfo, void (*)(addrinfo*)> list(raw, ::freeaddrinfo);

  std::vector<SocketAddress> result;
  for (const addrinfo* entry = list.get(); entry != nullptr; entry = entry->ai_next) {
    SocketAddress address;
    std::memcpy(&address.storage, entry->ai_addr, entry->ai_addrlen);
    address.length = entry->ai_addrlen;
    result.push_back(address);
  }
  return result;
}
```

Three decisions are worth a look.

**The order of the two checks.** `EAI_SYSTEM` means "look at `errno`", so it must be handled before any other call can overwrite `errno`. All other codes go through `gai_strerror`. A common wrong version uses `strerror(errno)` for everything. In our run the test then reported this:

```text
FAIL  TODO 3: a name that cannot exist: "resolve NAME: REASON", REASON from gai_strerror
      the message ends in " Message too long", expected "resolve NAME: Name or service not known"
```

"Message too long" was left behind by some call inside the lookup. Imagine searching for *that* in a log file.

**The guard comes directly after the check.** From the line with `list` on, the addresses are freed on every way out, also if `push_back` throws because memory is short. You used the same idea for descriptors in module 02. `UniqueFd` guards a number, this `unique_ptr` guards a C list.

**Copy bytes, not pointers.** `memcpy` takes the size from `ai_addrlen`. People who write `sizeof(sockaddr)` instead copy 16 bytes, which is right for IPv4 and cuts IPv6 in the middle:

```text
FAIL  TODO 3+4: resolve() of a numeric IPv6 address (is ai_family AF_UNSPEC?)
      test_address.cpp:63: found[0].to_string() was [2001:db8::]:443, expected [2001:db8::7]:443
```

The last part of the address is gone. The connection would go to a different machine.

If you forgot `ai_socktype`, `resolve("127.0.0.1", …)` returned 3 entries where 1 was expected: one each for TCP, UDP and raw access.

## TODO 5: tcp_connect

```cpp
// Connects to the first address of `host` that answers.
inline UniqueFd tcp_connect(const std::string& host, std::uint16_t port) {
  int last_error = 0;
  for (const SocketAddress& address : resolve(host, port, SOCK_STREAM)) {
    // SOCK_CLOEXEC: programs that we start later must not inherit this connection.
    UniqueFd fd(::socket(address.family(), SOCK_STREAM | SOCK_CLOEXEC, 0));
    if (!fd) {
      last_error = errno;   // for example, this machine has no IPv6
      continue;
    }
    last_error = detail::connect_socket(fd.get(), address);
    if (last_error == 0) return fd;
  }
  errno = last_error;
  throw_errno("connect to " + host + ':' + std::to_string(port));
}
```

Read the loop as a sentence: for each address, make a matching socket, try it, return the first that works, otherwise remember why it failed.

`UniqueFd` does the quiet part. Each failed attempt goes out of scope at the end of its round and is closed. With a plain `int` you would need a `close` on two paths, and most people forget one. The test makes 20 failing calls and counts the open descriptors. A leak shows up as `open_descriptors() was 28, expected 8`. On a device that retries every few seconds, such a leak uses up the limit of about a thousand descriptors within hours, and then *nothing* can be opened any more.

**A common wrong version** throws inside the loop as soon as one address fails. It works with every numeric address and with most names. The test uses the invented name "two-doors", whose first address refuses:

```text
FAIL  TODO 5: when the first address refuses, the next one is tried
      test_tcp.cpp:139: problem.message was connect to two-doors:47983: Connection refused, expected 
```

On your Pi, `localhost` is such a name: IPv6 first, then IPv4.

**The subtle part** is `last_error`. Why not use `errno` at the end? Because between the failed `connect` and the `throw`, the destructor of `UniqueFd` calls `close()`. A successful call is allowed to change `errno`. On Linux it rarely does, so the shortcut seems to work. Our test plays an unfriendly kernel that sets it to 0, and the shortcut reports error 0. You saw the principle in module 01: save `errno` immediately, or don't rely on it.

`detail::connect_socket` was given. If a signal interrupts `connect`, the kernel continues to connect in the background. By the standard, a second `connect` during that time fails with `EALREADY`, which is what the comment in the header refers to. Linux is more patient with a socket like ours and waits again, but code should not depend on that. So the function waits with `poll`, as lesson 4 described, until the attempt is over, and then asks the socket for the result with `SO_ERROR`.

## TODO 6: set_io_timeout

```cpp
// After this, a send or receive that makes no progress for `timeout` fails with EAGAIN.
// Without it a silent peer can block the program for ever. Zero switches the timeout off.
inline void set_io_timeout(int fd, std::chrono::milliseconds timeout) {
  timeval tv{};
  tv.tv_sec = static_cast<time_t>(timeout.count() / 1000);
  tv.tv_usec = static_cast<suseconds_t>(timeout.count() % 1000 * 1000);
  if (::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv) < 0) throw_errno("SO_RCVTIMEO");
  if (::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv) < 0) throw_errno("SO_SNDTIMEO");
}
```

The arithmetic is where it goes wrong. Two wrong versions, two different reactions:

| Written | For 1500 ms | Test says |
|---|---|---|
| `tv_usec = count % 1000` | 1 s + 500 **µs** | `SO_RCVTIMEO is 1004000 microseconds, expected 1500000` |
| everything in `tv_usec` | 1,500,000 µs | `SO_RCVTIMEO: Numerical argument out of domain` |

The second one is refused by the kernel: the microsecond part must be below one million. The first is worse, because it works, only shorter than you think. (It says 1004000 and not 1000500 because the kernel rounds up to its own clock ticks, 4 ms on this machine.)

Setting only `SO_RCVTIMEO` is the other common slip. Then a peer that stops reading can still freeze your device inside `send`.

## TODO 7: send_all

```cpp
// send() may accept only a part of the data, so keep going until everything is handed over.
// "Handed over" means the kernel has it, not that the peer has read it.
inline void send_all(int fd, ByteView data) {
  while (!data.empty()) {
    // MSG_NOSIGNAL: if the peer has gone we want the error EPIPE. The default is the signal
    // SIGPIPE, which kills the whole program.
    const ssize_t sent = ::send(fd, data.data(), data.size(), MSG_NOSIGNAL);
    if (sent < 0) {
      if (errno == EINTR) continue;
      throw_errno("send");
    }
    data = data.subspan(static_cast<std::size_t>(sent));
  }
}
```

`data` is a parameter, passed by value. A `ByteView` is only a pointer and a size, so the function can shrink its own copy, and the caller's data stays untouched.

Each line answers one question:

| Line | Question |
|---|---|
| `while (!data.empty())` | is anything left? (also correct for empty input) |
| `MSG_NOSIGNAL` | what if the peer has gone? |
| `if (errno == EINTR) continue;` | what if a signal came? |
| `throw_errno("send")` | what about everything else, timeouts included? |
| `data = data.subspan(…)` | what did the kernel take? |

**The classic wrong version** calls `send` once and ignores the result. On a good day all tests on a desk pass. Our bad-day kernel accepts 1000 bytes per call:

```text
FAIL  TODO 7: the kernel accepts only 1000 bytes per send: everything still arrives
      the peer got 1000 bytes, but you sent 20500
```

**The well-meant wrong version** also repeats after `EAGAIN`. "The data must go out!" But the caller has set a timeout in order to be released. With this loop the timeout never has an effect, and the watchdog of the test ends the program:

```text
FAIL  still not finished after 10 seconds. Does send_all repeat the call after EAGAIN? Only EINTR deserves that.
```

One limit of `send_all` you should know. If it throws in the middle of a message, you cannot tell how much was accepted. The stream now contains half a message, and there is no way to take it back. After a failed `send_all`, close the connection and start a new one. Never send the message again on the same socket.

## TODO 8: recv_some

```cpp
// Waits for data and returns how many bytes arrived: anything from 1 to buffer.size(),
// because TCP is a stream and does not keep message boundaries. 0 = the peer closed.
inline std::size_t recv_some(int fd, std::span<std::uint8_t> buffer) {
  // recv() with an empty buffer returns 0, which would look like "the peer closed".
  if (buffer.empty()) throw std::invalid_argument("recv_some: empty buffer");
  while (true) {
    const ssize_t received = ::recv(fd, buffer.data(), buffer.size(), 0);
    if (received >= 0) return static_cast<std::size_t>(received);
    if (errno != EINTR) throw_errno("recv");
  }
}
```

The loop runs a second time only after `EINTR`. Every successful `recv` returns at once, also with 0.

**A common wrong version** collects until the buffer is full. It feels thorough, and it brings back the idea of messages through the back door. The test sends 7 bytes, offers a buffer of 64, and the function waits for 57 bytes that never come. The other side is waiting too, for an answer. Both are silent until a timeout ends it.

The name was chosen as a warning. `send_all` can promise *all*, because the sender knows how much there is. The receiver does not know, so the honest name is *some*.

The empty-buffer check protects the meaning of 0. In this library, 0 means one thing only: the peer has finished.

## What the tests do not prove

They run on one machine, where packets are never lost and answers take microseconds. They cannot show you a slow Wi-Fi or a cut cable. This is why every module has a part "On the bench".

> **Pi 4B limit:** The Pi's Wi-Fi shares the air with your neighbours. Pauses of a second are not rare. The timeout belongs in the caller's hands for this reason: `tcp.hpp` contains no number of its own, and `ask.cpp` chose ten seconds because a *person* types the answer.

## Where these headers go next

| Module | Uses |
|---|---|
| 08 | `SocketAddress` tells a server who is calling. `recv_some` and `send_all` work the same on both ends |
| 09 | feeds the result of `recv_some`, whatever its size, into a decoder that finds the messages |
| 10 | `resolve(…, SOCK_DGRAM)` for UDP |
| 13 | replaces waiting with "tell me when something is there" |
| 14 | a `connect` with a timeout, on top of `resolve` |
| 16 | encryption underneath the same two operations: read some, write all |

Keep one sentence from this module: **the stream keeps the bytes and forgets the boundaries.** In module 08 you take the other chair, and answer the calls yourself.
