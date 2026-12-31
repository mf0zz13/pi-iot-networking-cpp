# Lab walkthrough: `nk/address.hpp` and `nk/tcp.hpp`

Keep your own version open beside this text. If your tests pass and your code looks different, compare the reasons and not the letters. The complete solution is in `m07-tcp-clients/lab/solution/include/nk/`. The failure messages below are real: each wrong version was built and tested on a Pi 4B.

## The idea behind it

Each function promises one thing, and says in its name how much. `send_all` promises *all*. `recv_some` promises only *some*. A caller who reads the names carefully makes no mistake.

## TODO 1: port

```cpp
std::uint16_t port() const {
  if (family() == AF_INET) return ntohs(reinterpret_cast<const sockaddr_in*>(&storage)->sin_port);
  if (family() == AF_INET6) return ntohs(reinterpret_cast<const sockaddr_in6*>(&storage)->sin6_port);
  return 0;
}
```

First the family, then the form that belongs to it, then the bytes the right way round.

| Wrong version | What the test says |
|---|---|
| without `ntohs` | `ipv4("192.168.1.23", 9000).port() was 10275, expected 9000` |
| only `AF_INET` | `ipv6("::1", 9000).port() was 0, expected 9000` |
| everything that isn't `AF_INET` is read as IPv6 | `other.port() was 9000, expected 0` |

The last one is interesting. In both forms the port stands at the same place, so you could leave out the question altogether, and IPv4 and IPv6 would still work. But then an address of a third kind gets a port that it doesn't have.

## TODO 2: to_string

```cpp
std::string to_string() const {
  char host[NI_MAXHOST];
  // NI_NUMERICHOST: print the number, do not go and ask DNS for a name.
  if (::getnameinfo(data(), length, host, sizeof host, nullptr, 0, NI_NUMERICHOST) != 0) {
    return "(unknown address)";
  }
  const std::string text = family() == AF_INET6 ? '[' + std::string(host) + ']' : host;
  return text + ':' + std::to_string(port());
}
```

`NI_NUMERICHOST` is more than a matter of taste. Without it, a line for your log would ask a server on the network for the name, and that can take seconds.

If you ignore the result of `getnameinfo`, nobody has written anything into `host`. Our wrong version had at least a zero in it: `was :0, expected (unknown address)`. Without that zero you print whatever lay there.

## TODO 3: ask the phone book

```cpp
addrinfo hints{};
hints.ai_family = AF_UNSPEC;       // IPv4 and IPv6 are both welcome
hints.ai_socktype = socktype;
hints.ai_flags = AI_NUMERICSERV;   // the port is already a number

const std::string what = "resolve " + host;   // before the call: making a text may change errno
addrinfo* raw = nullptr;
const int code = ::getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &raw);
if (code == EAI_SYSTEM) throw_errno(what);
// getaddrinfo has its own error codes and does not use errno for them.
if (code != 0) throw std::runtime_error(what + ": " + ::gai_strerror(code));
```

`EAI_SYSTEM` comes first, because only then `errno` counts, and nothing may come in between. The text is ready by then.

**A wrong version people write:** `throw_errno(what)` for every code, or `strerror(errno)`, which is the same mistake. The test asks for a name that can't exist:

```text
  FAIL  TODO 3: a name that cannot exist: "resolve NAME: REASON", REASON from gai_strerror
        the message ends in " Message too long", expected "resolve NAME: Name or service not known"
```

"Message too long" was left behind by some call deep inside the lookup.

**Another one:** no `ai_socktype`. Then `found.size() was 3, expected 1`: once for TCP, once for UDP, once for direct access.

## TODO 4: copy the forms

```cpp
const std::unique_ptr<addrinfo, void (*)(addrinfo*)> list(raw, ::freeaddrinfo);

std::vector<SocketAddress> result;
for (const addrinfo* entry = list.get(); entry != nullptr; entry = entry->ai_next) {
  SocketAddress address;
  std::memcpy(&address.storage, entry->ai_addr, entry->ai_addrlen);
  address.length = entry->ai_addrlen;
  result.push_back(address);
}
return result;
```

The first line was given. It is the guard from module 02, for a list in place of a descriptor. It says which type it guards, and which function frees it.

| Wrong version | What the test says |
|---|---|
| `sizeof(sockaddr)` bytes copied | `was [2001:db8::]:443, expected [2001:db8::7]:443` |
| `length` forgotten | `found[0].length was 0, expected 16` |
| the pointer copied, `&entry->ai_addr` | `found[0].family() was 40608, expected 2` |
| only the first entry | `found was 127.0.0.2:9000 , expected 127.0.0.2:9000 [2001:db8::7]:9000 127.0.0.1:9000` |

The first one is the worst. The connection goes to another machine, and the program believes that all is well. In the third one, 40608 is a piece of a memory address, read as a family.

## TODO 5: tcp_connect

```cpp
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
  const std::string what = "connect to " + host + ':' + std::to_string(port);
  errno = last_error;   // only now: making the text may change errno, and so may ~UniqueFd
  throw_errno(what);
}
```

Read it as a sentence: for each address make a socket, call, return the first that gets through, and otherwise note why.

The closing brace of the loop does the quiet work. `fd` ends there, and a socket that didn't get through is closed. If you wrote it with a plain `int`, you had to think of `close` on every way out. The test counts: `after 20 failed calls, 20 more descriptors are open than before`. A device that calls every few seconds has used up its thousand descriptors within hours. After that it can't open anything at all.

**A wrong version people write:** give up at the first failure. Every numeric address works, and nearly every name:

```text
  FAIL  TODO 5: when the first address refuses, the next one is tried
        the name has two addresses. The first refuses, and somebody listens at the second,
        but tcp_connect gave up: "connect to two-doors:59815: Connection refused"
```

**Another one:** `throw_errno("socket")` when there is no socket. It looks right, because that is what we do everywhere else. Here it means that a Pi without IPv6 can't call anybody who has an IPv6 address *as well*.

**The hidden one:** no `last_error`, and at the end you trust `errno`. The test plays an unfriendly kernel:

```text
  FAIL  TODO 5: the errno of the failed connect survives the clean-up
        expected "Connection refused", but got "connect to two-doors:54677: Success".
        close() has changed errno in between, and it may do that
```

On your Pi this version works, today. You would meet the message "Success" for a failure once in a year, in a log from somebody else's cellar.

`detail::connect_socket` was given. It is `finish_connect` from lesson 9, with the `connect` in front.

## TODO 6: set_io_timeout

```cpp
inline void set_io_timeout(int fd, std::chrono::milliseconds timeout) {
  timeval tv{};
  tv.tv_sec = static_cast<time_t>(timeout.count() / 1000);
  tv.tv_usec = static_cast<suseconds_t>(timeout.count() % 1000 * 1000);
  if (::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv) < 0) throw_errno("SO_RCVTIMEO");
  if (::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv) < 0) throw_errno("SO_SNDTIMEO");
}
```

| Wrong version | What the test says |
|---|---|
| `tv_usec = count % 1000` | `SO_RCVTIMEO is 1004000 microseconds, expected 1500000` |
| everything in `tv_usec` | `SO_RCVTIMEO: Numerical argument out of domain` |
| only the receiving side | `SO_SNDTIMEO is 0 microseconds, expected 1500000` |

The second one is refused by the kernel, so you notice it at once. The first one works, only for a shorter time than you think. (Why 1004000, and not 1000500? The kernel counts in steps of 4 ms here, and rounds up.) With the third one, a peer that doesn't read can still freeze your device, inside `send`.

## TODO 7: send_all

```cpp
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

`data` comes by value. It is only a pointer and a size, so the function can shorten its own copy, and the caller doesn't notice.

| Wrong version | What the test says |
|---|---|
| one `send`, and no loop | `the peer got 1000 bytes, but you sent 20500` |
| always from the beginning | `the right number of bytes, but they differ from byte 1000 on` |
| `0` in place of `MSG_NOSIGNAL` | `send() raised SIGPIPE, which normally kills the program` |
| `EINTR` thrown | `send_all threw "send: Interrupted system call" instead of calling send() again` |

**The one that means well** repeats after `EAGAIN`, too, because "the data has to go out". But the caller has set a limit in order to be released. In this loop the limit never has an effect:

```text
  FAIL  still not finished after 10 seconds. Does send_all repeat the call after EAGAIN? Only EINTR deserves that.
```

If `send_all` throws, nobody can say how much went out. So the rule of lesson 10 holds for every caller: close the connection, and begin again on a new one.

## TODO 8: recv_some

```cpp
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

The loop goes round a second time only after `EINTR`. Every success returns at once, and so does 0.

**A wrong version people write:** collect until the buffer is full. It feels thorough. The test sends 7 bytes and offers room for 64. The function waits for 57 more. The peer has said what it wanted and waits for an answer, and both are silent:

```text
  FAIL  still not finished after 10 seconds. Does recv_some wait until the buffer is full? One recv() is enough.
```

**Another one:** `return received > 0 ? received : 0;`. It turns every error into "the peer has finished". A timeout and a broken line then look like a proper end, and half a message counts as a whole one.

If you return -1 without a check, the test shows why the result has no sign: `count was 18446744073709551615, expected 3`.

## What the tests can't show

They run inside one machine. There, nothing gets lost, and an answer takes microseconds. Slow Wi-Fi, a closed laptop and a pulled cable you find on the bench only.

## Where these headers go next

| Module | Uses them for |
|---|---|
| 08 | your server: `SocketAddress` says who is calling, `recv_some` and `send_all` work the same on that side |
| 09 | whatever `recv_some` brings goes into a decoder that finds the messages |
| 10 | `resolve` with `SOCK_DGRAM`, for UDP |
| 14 | a call with a time limit of its own, on top of `resolve` |
| 16 | encryption, below the same two operations: read some, write all |

Keep one sentence from this module: **the stream keeps the bytes and forgets the boundaries.** In module 08 you change sides, and answer the calls yourself.
