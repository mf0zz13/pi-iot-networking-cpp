# When nobody answers: timeouts

**Where we are.** In lesson 3 you read a stream until `recv` returned 0. Whenever nothing had arrived, `recv` waited. That was comfortable, because the other side always did something in the end. A device in the field cannot rely on that.

## The problem: silence is not an event

Suppose your Pi waits for a command from a laptop, and then somebody pulls the laptop's network cable. What does your Pi notice?

Nothing. When a program ends, its kernel says goodbye, and you get your 0. A cut cable or a power failure says nothing. No packet arrives that could tell your Pi what happened. `recv` has no reason to return, so it waits: an hour, a week, until the next reboot.

It is like waiting for a call back. "They have nothing to say" and "their phone is broken" sound exactly the same. The only thing you can do is decide *how long you are willing to wait*.

> **Key term — timeout:** a limit on how long a call may wait. When it is over, the call returns with an error, even though nothing went wrong on your side.

## How it works, exactly

Every socket has options that you change with `setsockopt()`. Two of them limit waiting:

| Option | Limits |
|---|---|
| `SO_RCVTIMEO` | how long one `recv` waits for the first byte |
| `SO_SNDTIMEO` | how long one `send` waits for space (lesson 5) |

The value is a `timeval`, an old C struct with two numbers: whole seconds, and the rest in **micro**seconds. 1500 ms is 1 second and 500,000 microseconds. All zeros means "no limit", which is also the default. The microsecond part must stay below one million. If you put 1,500,000 into it, `setsockopt` fails with "Numerical argument out of domain" and no limit is set.

You set the option once per socket. From then on it applies to each call separately: every `recv` gets the full time again.

When the time is over, `recv` returns -1 and `errno` is `EAGAIN`. Its text is "Resource temporarily unavailable". Read it as "nothing here right now". The connection is still intact. You can call `recv` again, and data that arrives later is not lost.

So a `recv` with a timeout has four results that you must tell apart:

```text
 recv() returns
   |
   +-- > 0 ... that many bytes arrived
   |
   +-- 0 ..... the other side has finished (EOF)
   |
   +-- -1, look at errno:
          EAGAIN ... silence: the time is over
          EINTR .... a signal came in between: call again
          other .... the connection is broken
```

## The other visitor: EINTR

A **signal** is a short notice that the kernel delivers to a running program. Ctrl-C sends one, and so does Ctrl-Z. If a signal arrives while a system call is waiting, the call can be cut short. It returns -1 with `errno` set to `EINTR`, "interrupted". No data was lost and nothing is broken. For `recv` and `send` the right reaction is always the same: make the call again.

Module 01 said that `EINTR` only reaches programs that asked for signals. A socket with a timeout is the exception on Linux: there, pausing and continuing the program is enough. You can try that below.

`connect` needs a different reaction. If a signal cuts it short, the kernel **goes on connecting in the background**, and the standard does not promise that a second `connect` on the same socket works. Instead, you wait with `poll()` from module 03. This time you ask for `POLLOUT` ("tell me when I can write"), which is reported when the attempt is over. Then `getsockopt()` with `SO_ERROR` gives you the result: 0 for connected, otherwise an `errno` value. You don't have to write this. The lab gives you a function that does it.

Signals get their own lessons in module 14.

> **Common mistake:** Treating `EINTR` like any other error. The program runs for weeks, then a harmless signal arrives and it drops a good connection.

## See it in C++

`m07-tcp-clients/demos/patience.cpp`:

```cpp
// Waits for data, but not for ever.
//   patience IP PORT TIMEOUT_MS          for example: patience 127.0.0.1 5000 1500
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>  // timeval

#include <cerrno>
#include <chrono>
#include <cstring>
#include <iostream>
#include <string>

#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/ipv4.hpp"
#include "nk/unique_fd.hpp"

nk::UniqueFd connect_to(const std::string& ip, int port) {  // as in lesson 3
  sockaddr_in peer{};
  peer.sin_family = AF_INET;
  peer.sin_port = htons(static_cast<std::uint16_t>(port));
  peer.sin_addr.s_addr = htonl(nk::Ipv4Addr::parse(ip).value().value);
  nk::UniqueFd fd(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!fd) nk::throw_errno("socket");
  if (::connect(fd.get(), reinterpret_cast<const sockaddr*>(&peer), sizeof peer) != 0) {
    nk::throw_errno("connect");
  }
  return fd;
}

void limit_waiting(int fd, std::chrono::milliseconds limit) {
  timeval tv{};
  tv.tv_sec = limit.count() / 1000;            // whole seconds
  tv.tv_usec = limit.count() % 1000 * 1000;    // the rest, in MICROseconds
  if (::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv) != 0) nk::throw_errno("setsockopt");
}

int main(int argc, char** argv) {
  if (argc != 4) {
    std::cerr << "usage: patience IP PORT TIMEOUT_MS\n";
    return 2;
  }
  try {
    const nk::UniqueFd fd = connect_to(argv[1], std::stoi(argv[2]));
    limit_waiting(fd.get(), std::chrono::milliseconds(std::stoi(argv[3])));

    nk::Bytes buffer(1024);
    for (int silences = 0; silences < 3;) {
      const auto start = std::chrono::steady_clock::now();
      const ssize_t received = ::recv(fd.get(), buffer.data(), buffer.size(), 0);
      const int error = errno;  // save it before anything else can change it
      const auto waited = std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::steady_clock::now() - start);
      std::cout << "after " << waited.count() << " ms: ";

      if (received > 0) {
        std::cout << received << " bytes\n";
        silences = 0;
      } else if (received == 0) {
        std::cout << "the other side has finished\n";
        return 0;
      } else if (error == EAGAIN) {
        ++silences;
        std::cout << "nothing (" << std::strerror(error) << ")\n";
      } else if (error == EINTR) {
        std::cout << "interrupted by a signal, asking again\n";
      } else {
        errno = error;
        nk::throw_errno("recv");
      }
    }
    std::cout << "three silences in a row: giving up\n";
    return 1;
  } catch (const std::exception& problem) {
    std::cerr << problem.what() << "\n";
    return 1;
  }
}
```

The lines that matter:

- `limit.count() / 1000` and `limit.count() % 1000 * 1000` split milliseconds into seconds and microseconds. Look at the second one: `%` gives the leftover milliseconds, and `* 1000` turns them into microseconds.
- `const int error = errno;` right after `recv`. The clock and `std::cout` run before we look at the value, and they are allowed to change `errno`. This is the habit from module 01.
- The program counts silences **in a row**. Any data resets the count. "Three silences" is our decision, not TCP's.
- `EINTR` does not count as a silence.

## Run it

Terminal A: `nc -l 5000`. Terminal B:

```text
pi@sentinel:~/course/code $ g++ -std=c++20 -Wall -Wextra -Inetkit/include \
    m07-tcp-clients/demos/patience.cpp -o /tmp/patience
pi@sentinel:~/course/code $ /tmp/patience 127.0.0.1 5000 1500
```

Wait two seconds, type `hello` in terminal A, then `again`, then do nothing:

```text
after 1507 ms: nothing (Resource temporarily unavailable)
after 686 ms: 6 bytes
after 1001 ms: 6 bytes
after 1512 ms: nothing (Resource temporarily unavailable)
after 1507 ms: nothing (Resource temporarily unavailable)
after 1531 ms: nothing (Resource temporarily unavailable)
three silences in a row: giving up
```

Two details. `hello` came *after* a timeout and was received normally: a timeout does not damage the connection. And the waits are a little longer than 1500 ms. The kernel promises "not shorter", never "exactly".

> **Pi 4B limit:** Linux on the Pi is not a real-time system. Another program may hold the processor when your time is over, so a timeout can be some milliseconds late, and more on a busy or hot Pi. Use timeouts for "give up after about 2 seconds", never to time a precise pulse on a pin.

Now meet `EINTR`. Restart both programs. While `patience` waits, press **Ctrl-Z** in terminal B. That stops the program, like a pause button. Type `fg` and Enter to continue it:

```text
after 901 ms: interrupted by a signal, asking again
after 1510 ms: nothing (Resource temporarily unavailable)
after 1507 ms: nothing (Resource temporarily unavailable)
after 1535 ms: nothing (Resource temporarily unavailable)
three silences in a row: giving up
```

The wake-up signal cut the first `recv` short. Because the program calls again, nothing else happened. The interruption did not count as a silence, so there are still three "nothing" lines.

## How long is long enough?

There is no correct number, only a trade-off:

| Timeout | Good | Bad |
|---|---|---|
| short (200 ms) | reacts quickly | gives up on slow but healthy connections |
| long (60 s) | tolerates bad Wi-Fi | the device looks frozen |

On a home network an answer takes a few milliseconds, across the internet perhaps 200. A few seconds is a reasonable start for a question that should be answered at once.

One call does not listen to `SO_RCVTIMEO`: `connect`. If no answer comes at all, for example because a firewall drops your packets, it keeps trying for about two minutes, whatever `SO_RCVTIMEO` says. In module 14 you build a `connect` with a limit of its own. For now, know that a client that seems stuck at start-up is probably in there.

> **On the bench:** A device without a screen has to show waiting somehow. From the tutorial on, yellow means "connecting or waiting for something". A yellow LED that never goes off is a missing timeout that you can see from across the room.

## Check yourself

1. You want 250 ms. What goes into `tv_sec` and `tv_usec`?

<details><summary>Answer</summary><code>tv_sec = 0</code>, <code>tv_usec = 250000</code>. Writing 250 would mean a quarter of a millisecond.</details>

2. `recv` returned -1 and `errno` is `EAGAIN`. May you use the socket again?

<details><summary>Answer</summary>Yes. The connection is intact. Only this one wait was given up. Whether to continue is a decision of your program.</details>

3. Somebody pulls the plug of the other machine. Your `recv` has no timeout. What does it return, and when?

<details><summary>Answer</summary>Nothing, never. No packet arrives to tell your kernel that the other side is gone, so the call keeps on waiting.</details>

## Recap

- A lost peer is silent, and without a timeout `recv` waits for ever.
- `SO_RCVTIMEO` limits each `recv`. `EAGAIN` then means "nothing yet", and the connection still works.
- After `EINTR`, call `recv` or `send` again. Only `connect` is different: it continues in the background.

Waiting for data is half of the story. Sending can also stop half-way, and in one case it ends your whole program without a word. That is the next lesson.
