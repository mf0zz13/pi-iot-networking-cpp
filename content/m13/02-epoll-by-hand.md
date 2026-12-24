# epoll by hand

**Where we are.** In lesson 1 you watched two descriptors with one `poll()`, and learned to read without waiting. Now you build a server on these two habits. It keeps talking to everybody while one client is silent. That is the problem module 08 left open, solved without a single extra thread.

## A standing order

Every `poll()` call starts from nothing. You hand over the whole list, the kernel looks at each entry, and you then search the whole list for the ones that are marked. Do that a hundred times a second with 500 clients, and most of the work is reading lists in which nothing happened.

It is like ringing a newsagent every morning and reading out all the papers you are interested in. Nobody does that. You place a standing order once, and from then on you hear only what is new.

**epoll** is the standing order. The kernel keeps the list. There are three calls:

| Call | Meaning |
|---|---|
| `epoll_create1(EPOLL_CLOEXEC)` | open an empty list; it is a descriptor itself |
| `epoll_ctl(epoll, OP, fd, &event)` | change one entry |
| `epoll_wait(epoll, ready, max, ms)` | sleep until something is ready, and get *only* the ready ones |

`EPOLL_CLOEXEC` is an old friend with a new prefix: like `O_CLOEXEC` in module 03, it keeps the descriptor away from programs that we start.

`OP` is `EPOLL_CTL_ADD`, `EPOLL_CTL_MOD` (change what we wait for) or `EPOLL_CTL_DEL`. The timeout works as in `poll()`: -1 waits for ever, 0 only looks.

An entry is an `epoll_event`. It has two parts:

```text
 epoll_event
 +---------------------+------------------------------+
 | events              | data                         |
 | EPOLLIN, EPOLLOUT   | 64 bits of YOUR choice       |
 +---------------------+------------------------------+
   what to wait for      comes back with every report,
                         unchanged: "who is this?"
```

`data` is a note to yourself. The kernel never looks at it. When the descriptor is ready, you get your own note back. The simplest note is the descriptor number: `data.fd = fd`. (`data` is a *union*: several names for the same 64 bits. Use one of them and stay with it.)

| Bit | Reported when |
|---|---|
| `EPOLLIN` | there is something to read, or the other side has finished sending |
| `EPOLLOUT` | there is room for output |
| `EPOLLHUP` | both directions are closed |
| `EPOLLERR` | the connection is broken |

The last two are reported even if you did not ask for them.

A **listening** socket is ready to read when a visitor is in the queue. So `accept()` needs no special treatment. The front door is one more descriptor on the list.

## Level or edge?

There are two ways in which epoll can tell you about ten waiting bytes.

> **Key term — level-triggered:** epoll reports a descriptor on *every* `epoll_wait()` for as long as it is ready. This is the default, and it is how `poll()` behaves.

> **Key term — edge-triggered:** epoll reports a descriptor only when something *new* arrives. You ask for it with the extra bit `EPOLLET`.

Level is a warning light that stays on while the tank is low. Edge is a beep at the moment it becomes low. If you miss the beep, nobody repeats it.

`demos/level_or_edge.cpp` sends ten bytes once. The handler reads only four per turn:

```text
$ ./build/m13/level_or_edge
level-triggered (the default)
  turn 1: read '0123'
  turn 2: read '4567'
  turn 3: read '89'
  turn 4: nothing reported
edge-triggered (EPOLLET)
  turn 1: read '0123'
  turn 2: nothing reported
  turn 3: nothing reported
  turn 4: nothing reported
```

With edge-triggering, six bytes are left lying there until the client sends more. If the client is waiting for our answer, it never will, and both sides wait for ever. Whoever uses `EPOLLET` must read until `EAGAIN` every time.

It saves some system calls on very busy servers. We do not need that. **netkit is level-triggered.** A handler may then read a part and leave the rest for the next turn. That is also fair: a client that sends without a pause gets one read per turn, like everybody else.

## See it in C++

`demos/epoll_echo.cpp` sends back what it receives, to any number of clients:

```cpp
// An echo server for many clients at once, in one thread, with epoll by hand.
//   epoll_echo [port]        stop it with Ctrl-C
#include <fcntl.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstdint>
#include <iostream>
#include <map>
#include <string>
#include <system_error>
#include <utility>

#include "nk/error.hpp"
#include "nk/tcp_server.hpp"
#include "nk/unique_fd.hpp"

void do_not_wait(int fd) {
  const int flags = ::fcntl(fd, F_GETFL);
  if (flags < 0 || ::fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) nk::throw_errno("fcntl");
}

// Puts fd on the kernel's list. With every event we get data.fd back unchanged.
void watch(int epoll, int fd) {
  epoll_event wanted{};
  wanted.events = EPOLLIN;
  wanted.data.fd = fd;
  if (::epoll_ctl(epoll, EPOLL_CTL_ADD, fd, &wanted) < 0) nk::throw_errno("epoll_ctl");
}

// Returns false when the client has gone.
bool echo_once(int fd) {
  std::array<std::uint8_t, 1024> buffer;
  const ssize_t got = ::read(fd, buffer.data(), buffer.size());
  if (got < 0) return errno == EAGAIN || errno == EINTR;
  if (got == 0) return false;
  // What the kernel does not take now is lost. Lesson 5 repairs that.
  return ::send(fd, buffer.data(), static_cast<std::size_t>(got), MSG_NOSIGNAL) >= 0 || errno == EAGAIN;
}

int main(int argc, char** argv) {
  try {
    const auto port = static_cast<std::uint16_t>(argc > 1 ? std::stoi(argv[1]) : 5130);
    const nk::UniqueFd listener = nk::tcp_listen(port);
    do_not_wait(listener.get());

    const nk::UniqueFd epoll(::epoll_create1(EPOLL_CLOEXEC));
    if (!epoll) nk::throw_errno("epoll_create1");
    watch(epoll.get(), listener.get());
    std::cout << "echo server on 127.0.0.1:" << nk::local_port(listener.get()) << std::endl;

    std::map<int, nk::UniqueFd> clients;   // descriptor number → its owner
    while (true) {
      std::array<epoll_event, 16> ready;
      const int count = ::epoll_wait(epoll.get(), ready.data(), static_cast<int>(ready.size()), -1);
      if (count < 0) {
        if (errno == EINTR) continue;
        nk::throw_errno("epoll_wait");
      }
      for (int i = 0; i < count; ++i) {
        const int fd = ready[static_cast<std::size_t>(i)].data.fd;
        if (fd == listener.get()) {
          try {
            nk::Accepted visitor = nk::tcp_accept(listener.get());
            const int number = visitor.fd.get();
            do_not_wait(number);
            watch(epoll.get(), number);
            clients.emplace(number, std::move(visitor.fd));
            std::cout << "+ client " << number << ", now " << clients.size() << std::endl;
          } catch (const std::system_error& problem) {
            if (problem.code().value() != EAGAIN) throw;   // EAGAIN: the visitor left already
          }
        } else if (!echo_once(fd)) {
          clients.erase(fd);   // closes it, and closing takes it off the kernel's list
          std::cout << "- client " << fd << ", now " << clients.size() << std::endl;
        }
      }
    }
  } catch (const std::exception& problem) {
    std::cerr << "epoll_echo: " << problem.what() << "\n";
    return 1;
  }
}
```

Walk through one turn:

- `epoll_wait()` with -1 is the only place where the program sleeps.
- It fills `ready` with up to 16 reports. If 40 clients are ready, the other 24 come in the next turns. Nothing is lost, because we are level-triggered.
- `fd == listener.get()`: somebody is at the door. `tcp_accept()` from module 08 takes one visitor. If more are waiting, the listener is still ready and is reported again.
- **The listener is non-blocking too.** A visitor can knock and run away before we get to `accept()`. A blocking `accept()` would then wait for the next one, and everybody else with it. On a non-blocking listener, `tcp_accept()` throws a `system_error` with the code `EAGAIN` when nobody is there. We catch that one and carry on.
- `clients` is a `std::map`, a table from a key to a value. The key is the descriptor number, and the value is its owner. `clients.erase(fd)` destroys the `UniqueFd`, and that closes the socket.
- When the last copy of a descriptor is closed, the kernel takes it off the epoll list by itself. That is convenient here. Lesson 3 shows why we will soon prefer to say it explicitly.

## Run it

Three windows. Window 1: the server. Window 2: `nc 127.0.0.1 5130`, and type nothing. That is the client that blocked everything in module 08. Window 3: a second `nc`, and type a line:

```text
$ nc 127.0.0.1 5130
is anybody there?
is anybody there?
```

The second line is the answer, and it comes at once. The silent client harms nobody. Press Ctrl-C in both clients. Window 1:

```text
pi@sentinel:~/course/code $ ./build/m13/epoll_echo
echo server on 127.0.0.1:5130
+ client 5, now 1
+ client 6, now 2
- client 6, now 1
- client 5, now 0
```

While it runs, ask the system about the process. `nlwp` is its number of threads and `rss` the memory it uses, in KiB:

```text
$ ps -o nlwp,pcpu,rss,cmd -C epoll_echo
NLWP %CPU   RSS CMD
   1  0.0  3872 ./build/m13/epoll_echo
```

One thread, no processor time, under 4 MB.

> **Pi 4B limit:** In module 12 every client cost a thread, with its own stack and its own place in the scheduler. Here a further client costs a descriptor, an entry in a map and the kernel's socket buffers. The next limit is a different one: a process may have 1024 open descriptors by default (`ulimit -n` shows yours). A server should stop taking visitors long before that. The lab's server stops at 100.

What epoll does *not* give you is more speed for calculations. If one handler computes for two seconds, everybody waits for two seconds. A loop is right when the program mostly waits. For long calculations, module 12's thread pool is still the tool.

> **Common mistake:** Calling a blocking function inside the loop: `std::this_thread::sleep_for`, `send_all` to a slow client, or `resolve`, which can wait for a DNS server for seconds. One such call, and you are back in module 08.

> **On the bench:** Leave the server and the silent client running, and press the breadboard button. Nothing happens, of course: nobody watches it. The button has a descriptor, `bench.button->fd()`. Which line would you add to `epoll_echo.cpp` to put it on the list? The tutorial starts there.

## Check yourself

1. 40 clients send something at the same moment, and `ready` has room for 16. What happens to the other 24?

<details><summary>Answer</summary>They stay ready, so the next calls of <code>epoll_wait()</code> report them. The size of the array limits one turn, not the server.</details>

2. A level-triggered handler does nothing when its descriptor is reported: it neither reads nor removes it. What do you see?

<details><summary>Answer</summary>The descriptor stays ready, so <code>epoll_wait()</code> returns immediately, again and again. The program uses a whole core. If your server ever does that, look for an event that nobody handles.</details>

3. Why must the listener be non-blocking, although epoll says that a visitor is there?

<details><summary>Answer</summary>Between the report and our <code>accept()</code>, the visitor may give up. Then <code>accept()</code> has nobody to return and would wait.</details>

## Recap

- The kernel keeps the list. `epoll_wait()` returns only what is ready, with your own note attached.
- Level-triggered epoll repeats itself until you have dealt with the event. netkit relies on that.
- One thread is enough as long as no handler ever waits.

Our loop knows exactly two kinds of descriptor, and it tells them apart with `if`. With a button, a keyboard and a timer, that `if` grows into a tangle. The next lesson replaces it.
