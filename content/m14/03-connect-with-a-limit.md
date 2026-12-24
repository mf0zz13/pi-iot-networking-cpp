# Connecting with a time limit

**Where we are.** `tcp_connect` from module 07 works well as long as somebody answers, even if the answer is "no". This lesson is about the other case: nobody answers at all. Then the call waits, and with it everything else in your loop: the button, the timers, Ctrl-C.

## Letting it ring

You call a friend. Three things can happen. They pick up. A voice says that the number does not exist. Or it rings, and rings. In the first two cases you know where you stand within a second. In the third, *you* have to decide when to hang up.

TCP is the same:

| What is at the other end | What comes back | `connect` | How long |
|---|---|---|---|
| a program that listens | "come in" | succeeds | milliseconds |
| a machine, but nothing on this port | "no" | `ECONNREFUSED` | milliseconds |
| no machine with this address in your own network | nothing (ARP gets no answer) | `EHOSTUNREACH` | about 3 seconds |
| a firewall that drops packets; a machine that vanished behind the router | nothing | `ETIMEDOUT` | more than 2 minutes |

Why so long in the last row? From here, "vanished" and "slow" look the same. So Linux sends the first packet of the handshake again and again, with growing pauses. In our measurement it gave up after 134.8 seconds.

For a file download that may be fine. For a device with one loop it means more than two minutes in which it looks dead.

> **Pi 4B limit:** The Pi 4B often sits behind home Wi-Fi, where vanished peers are everyday life: a router restarts, a laptop closes its lid. And it has no screen to say "still connecting". Its yellow LED must not freeze together with the program.

## Start now, look later

The answer is a **non-blocking connect**. You know non-blocking `read` from module 13: it does what it can now, and says `EAGAIN` for "not yet". A non-blocking `connect` starts the handshake, returns at once, and says "not yet" in its own word:

> **Key term — EINPROGRESS:** the `errno` value of a non-blocking `connect` that has been started. It is not a failure. The kernel goes on working on it in the background.

When the attempt is over, the socket becomes **writable**. So you wait for `POLLOUT` with `poll`, and `poll` takes a time limit. Module 07 mentioned this way for one rare case, a `connect` that a signal had cut short. Now it becomes the normal way.

```text
 socket(... | SOCK_NONBLOCK)
          |
       connect()
          |
   0 -----+----- -1
   |              |
 done      errno EINPROGRESS?  -- no --> failed at once
                  | yes
                  v
        poll(POLLOUT, limit)
           |            |
       writable     time is over --> ETIMEDOUT, close
           |
           v
     getsockopt(SO_ERROR)
        |          |
        0        a number
        |          |
    connected   failed, and this is why
```

The last box is the one people forget. "Writable" does not mean "connected". It means "the attempt is over". A refused connection is writable, too. The result sits in the socket, as an `errno` value, and you collect it:

> **Key term — SO_ERROR:** a socket option that holds the pending error of a socket. `getsockopt` reads it. 0 means that everything is fine.

## See it in C++

`demos/connect_limit.cpp` tries one address, with a limit that you choose:

```cpp
// Tries to connect, but not for longer than you allow.
//   connect_limit HOST PORT LIMIT_MS
#include <poll.h>
#include <sys/socket.h>

#include <cerrno>
#include <chrono>
#include <cstring>
#include <iostream>
#include <string>

#include "nk/address.hpp"
#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

// Returns 0 when connected, otherwise the errno value that says why not.
int connect_within(int fd, const nk::SocketAddress& address, int limit_ms) {
  if (::connect(fd, address.data(), address.length) == 0) return 0;
  if (errno != EINPROGRESS) return errno;   // failed at once
  std::cout << "connect() came back at once: " << std::strerror(errno) << "\n";

  pollfd waiter{fd, POLLOUT, 0};
  const int count = ::poll(&waiter, 1, limit_ms);
  if (count < 0) return errno;
  if (count == 0) return ETIMEDOUT;   // no answer yet, and we do not want to wait longer

  int result = 0;   // the attempt is over: ask how it ended
  socklen_t size = sizeof result;
  if (::getsockopt(fd, SOL_SOCKET, SO_ERROR, &result, &size) < 0) return errno;
  return result;
}

int main(int argc, char** argv) {
  if (argc != 4) {
    std::cerr << "usage: connect_limit HOST PORT LIMIT_MS\n";
    return 2;
  }
  try {
    const auto port = static_cast<std::uint16_t>(std::stoi(argv[2]));
    const nk::SocketAddress address = nk::resolve(argv[1], port, SOCK_STREAM).front();
    const nk::UniqueFd fd(
        ::socket(address.family(), SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0));
    if (!fd) nk::throw_errno("socket");

    const auto start = std::chrono::steady_clock::now();
    const int error = connect_within(fd.get(), address, std::stoi(argv[3]));
    const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start);
    std::cout << address.to_string() << ": " << (error == 0 ? "connected" : std::strerror(error))
              << " after " << took.count() << " ms\n";
    return error == 0 ? 0 : 1;
  } catch (const std::exception& problem) {
    std::cerr << problem.what() << "\n";
    return 1;
  }
}
```

- `SOCK_NONBLOCK` goes straight into `socket()`. This saves the two `fcntl` calls.
- `connect_within` returns an `errno` value and never throws. The caller decides whether a failure is a disaster or the normal case. For a program with several addresses to try, it is the normal case.
- `ETIMEDOUT` in the third step is *our* decision. The kernel did not say it. It would still be trying.
- There is no call to cancel the attempt. Closing the socket does that, and here `UniqueFd` does the closing.

## Run it

You need a listener, a closed port and a silent one. The third is hard to find on one desk, so `demos/silent_port.cpp` makes one. It is a listener with room for one waiting connection, and it never calls `accept`. It fills that room itself. After that, Linux ignores every further attempt, just like a machine that has gone.

In a second SSH window start `nc -lk 5140`, and in a third:

```text
pi@sentinel:~/course/code $ ./build/m14/silent_port
port 36307 is silent now. Press Enter to end.
```

Now the three calls. Port 5141 is closed:

```text
$ ./build/m14/connect_limit 127.0.0.1 5140 2000
connect() came back at once: Operation now in progress
127.0.0.1:5140: connected after 0 ms
$ ./build/m14/connect_limit 127.0.0.1 5141 2000
connect() came back at once: Operation now in progress
127.0.0.1:5141: Connection refused after 0 ms
$ ./build/m14/connect_limit 127.0.0.1 36307 2000
connect() came back at once: Operation now in progress
127.0.0.1:36307: Connection timed out after 2002 ms
```

All three begin alike. Only the end differs. And here is an address in our practice network that no machine uses, with a limit of 20 seconds:

```text
connect() came back at once: Operation now in progress
192.168.1.99:5140: No route to host after 3078 ms
```

"No route to host" is a little misleading here. The Pi knew the way to its own network. It asked with ARP (module 06), three times, and nobody answered.

> **On the bench:** Pick an address in your own network that is free, such as the highest one your router never gives out. Try it with a limit of 20000, then with 1000. Which `errno` text do you get each time, and who decided it: the kernel or you?

## Three refinements for the lab

The demo is good enough to understand. A library function needs three more things.

**1. A deadline, not a duration.** Signals can interrupt both calls. After `EINTR` from `connect`, the kernel goes on connecting in the background, so treat it like `EINPROGRESS`: wait, then ask `SO_ERROR`. `poll` is different. If a signal interrupts `poll`, it returns `EINTR` and you call it again. With the same 2000 ms? Then a program that gets a signal every second waits for ever. Decide once *when* it is over, and compute before each `poll` how much is left:

```cpp
const auto deadline = std::chrono::steady_clock::now() + 2000ms;
// before each poll():
const auto left = deadline - std::chrono::steady_clock::now();
```

> **Key term — deadline:** a point in time, in contrast to a duration. You can pass it through several function calls, and nobody can start counting from the beginning again.

There is a small trap in "how much is left". `poll` wants whole milliseconds. If 0.4 ms are left and you round *down*, you ask for 0, return at once, ask again for 0, and spin. So round up: `std::chrono::ceil<std::chrono::milliseconds>(left)`. `poll` takes an `int`, and `count()` returns a 64-bit number, so limit the value first and then convert it with `static_cast<int>`.

`poll` also reports trouble that you did not ask for. `POLLERR` and `POLLHUP` are the counterparts of `EPOLLERR` and `EPOLLHUP` from module 13, and they can come although `events` contains only `POLLOUT`. A return value above 0 therefore means "something has happened, go and look". For a `connect`, `SO_ERROR` is where you look.

**2. A fair share for each address.** `resolve` can return several addresses, typically an IPv6 one and an IPv4 one. Suppose the first is silent and you have 6 seconds. If the first may use them all, the second, which works, never gets a proper chance. So divide the time that is left by the number of addresses not tried yet:

| Try | Time left | Addresses left | Share |
|---|---|---|---|
| first, silent | 6 s | 2 | 3 s |
| second | 3 s | 1 | 3 s |

If the first is *refused* after a millisecond, the second gets nearly the whole 6 seconds. That is why you divide again before each try.

**3. Blocking again at the end.** The caller expects an ordinary socket, as from `tcp_connect`. So the function switches `O_NONBLOCK` off before it returns. `nk::Connection` switches it on again when it needs to.

> **Common mistake:** Believing that the limit covers everything. `resolve` asks a DNS server, and that call has its own limits inside the C library. It can take several seconds, too.

## The price we accept

`tcp_connect_timeout`, which you write in the lab, still *waits* inside `poll`, up to its limit. Called from a handler, it stops the loop for that time. It is possible to register the half-open socket in the loop and wait there. That is a stretch goal. For Sentinel we choose the simple way with a limit of 2 seconds: while the device is not connected, it has little else to do, and 2 seconds of a sleeping button are bearable. 134 would not be.

## Check yourself

1. `connect` returned -1 with `EINPROGRESS`, `poll` returned 1. A program now sends its first message. What did it forget?

<details><summary>Answer</summary>To read <code>SO_ERROR</code>. The attempt is over, but it may have failed. The message would then fail with a surprising error.</details>

2. A port refuses you after 0 ms. Your limit is 2000 ms. How long does the program wait?

<details><summary>Answer</summary>It does not wait. The socket becomes ready when the refusal arrives, and <code>poll</code> returns. The limit only matters when no answer comes.</details>

3. You have 9 seconds and three addresses. The first is refused at once, the second is silent. How long do you wait for the second?

<details><summary>Answer</summary>About 4.5 seconds: nearly 9 seconds are left, for two addresses.</details>

## Recap

- No answer is the expensive case: Linux tries for more than two minutes unless you set a limit.
- Non-blocking `connect`, `poll` for `POLLOUT`, then ask `SO_ERROR` how it ended.
- Count towards a deadline, round up, and share the time between the addresses.

You can now give up on a peer that never answered. What about one that answered for hours and then fell silent?
