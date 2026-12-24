# Reads that do not wait

**Where we are.** In module 08 one silent client stopped the whole server. In module 12 you gave every client its own thread. That works, but each thread needs memory, and shared data needs locks. This module takes the other way out: one thread, many sockets, no locks. It begins with a tool you already know from module 03.

## The waiter who never sits down

Module 08 had a clerk at one counter. Now think of a waiter in a restaurant. The waiter does not sit down with table 4 until table 4 has decided. They look round the room, go where a hand is up, take that order and walk on. One waiter serves ten tables this way, because the guests spend most of their time reading the menu.

Two habits make this work:

1. **Look at all tables at once** and see who is ready.
2. **Never stand and wait at a table.** If a guest says "one moment", you say "I'll be back", and leave.

The first habit is `poll()`. The second one is new.

## Habit 1: one poll, many descriptors

In module 03 you gave `poll()` one descriptor, the button. It takes an array:

```cpp
std::array<pollfd, 2> waiting{{{button_fd, POLLIN, 0}, {socket_fd, POLLIN, 0}}};
::poll(waiting.data(), waiting.size(), -1);
```

The call sleeps until *any* of them has something, and marks which ones in `revents`. A button and a socket have nothing in common, except that both are descriptors. For `poll()` that is enough.

> **Key term — readiness:** a descriptor is *ready to read* if a `read()` would return at once, with data or with the news that the other side has closed. It is *ready to write* if the kernel has room for more output.

## Habit 2: never wait at a table

Readiness is a promise about **one** call. "Ready" means that there is something. It does not say how much. So a loop like this one falls into the old trap:

```cpp
while (true) {
  const std::size_t n = nk::recv_some(fd, buffer);   // 1st call: fine. 2nd call: waits!
  ...
}
```

The first call returns five bytes. The second finds nothing and waits, and the whole server waits with it. Writing has the same problem: `send_all()` waits when the client is slow to read.

The cure is a switch on the descriptor itself. After it, the kernel never puts us to sleep in `read()` or `send()`. It says "not now" instead.

> **Key term — non-blocking descriptor:** a descriptor with the flag `O_NONBLOCK`. A call that would have to wait returns -1 at once, with `errno` set to `EAGAIN`.

You switch it on with `fcntl()`, the system call that reads and changes a descriptor's flags:

```cpp
const int flags = ::fcntl(fd, F_GETFL);          // read the flags that are set
::fcntl(fd, F_SETFL, flags | O_NONBLOCK);        // write them back with one more
```

`F_SETFL` replaces *all* the flags. Leave out the first line and you erase the ones that somebody else set. `O_APPEND` is such a flag: you gave it to `open()` for the log file in module 01. This is the "set one bit, keep the others" pattern from module 04.

You have met `EAGAIN` before. In module 07 it meant "the timeout is over". Here it means "nothing to do now, come back later". It is not a failure. It is the most ordinary answer in this module.

A read now has four answers, and each asks for a different reaction:

| `read()` returns | Meaning | What to do |
|---|---|---|
| more than 0 | that many bytes | use them |
| 0 | the other side has finished sending | close |
| -1, `EAGAIN` | nothing now | go back to waiting |
| -1, anything else | broken | close, or report a bug |

`EINTR` stays what it was: a signal interrupted us, so call again.

> **Common mistake:** Treating -1 as "the client is gone". With a non-blocking socket, that throws out every client that pauses for a moment. Always look at `errno` first.

## See it in C++

`demos/ready_or_not.cpp` shows both habits. `socketpair()` is a gift for experiments: it creates two sockets that are already connected to each other, so one small program can play both sides. (`SOCK_CLOEXEC` is the flag from module 07: a program that we start does not inherit the descriptor.) The button is the `FakeInput` from module 03, so that everybody gets the same output.

```cpp
// One poll() for two descriptors, then the answers of a socket that is not allowed to wait.
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <iostream>

#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/gpio.hpp"
#include "nk/tcp.hpp"
#include "nk/unique_fd.hpp"

void look(int button_fd, int socket_fd) {
  std::array<pollfd, 2> waiting{{{button_fd, POLLIN, 0}, {socket_fd, POLLIN, 0}}};
  if (::poll(waiting.data(), waiting.size(), 0) < 0) nk::throw_errno("poll");
  std::cout << "button " << ((waiting[0].revents & POLLIN) != 0 ? "READY" : "quiet") << ", socket "
            << ((waiting[1].revents & POLLIN) != 0 ? "READY" : "quiet") << "\n";
}

void try_read(int fd) {
  std::array<std::uint8_t, 64> buffer;
  const ssize_t got = ::read(fd, buffer.data(), buffer.size());
  if (got > 0) {
    std::cout << "read: " << got << " bytes\n";
  } else if (got == 0) {
    std::cout << "read: 0, the other side has closed\n";
  } else if (errno == EAGAIN) {
    std::cout << "read: EAGAIN (" << std::strerror(errno) << ")\n";
  } else {
    nk::throw_errno("read");
  }
}

int main() {
  try {
    nk::FakeInput button;   // the fake from module 03, so that everybody sees the same output

    // Two sockets that are connected to each other: a conversation with both ends in our hand.
    int ends[2];
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, ends) < 0) nk::throw_errno("socketpair");
    const nk::UniqueFd ours(ends[0]);
    nk::UniqueFd theirs(ends[1]);

    std::cout << "-- one poll, two descriptors\n";
    look(button.fd(), ours.get());
    button.press();
    look(button.fd(), ours.get());
    nk::send_all(theirs.get(), nk::as_bytes("hello"));
    look(button.fd(), ours.get());

    std::cout << "-- reading without waiting\n";
    const int flags = ::fcntl(ours.get(), F_GETFL);
    if (flags < 0 || ::fcntl(ours.get(), F_SETFL, flags | O_NONBLOCK) < 0) nk::throw_errno("fcntl");
    try_read(ours.get());
    try_read(ours.get());   // a blocking socket would stop the program here, for ever

    std::cout << "-- writing without waiting, while nobody reads\n";
    const nk::Bytes block(150'000);
    while (true) {
      const ssize_t taken = ::send(ours.get(), block.data(), block.size(), MSG_NOSIGNAL);
      if (taken < 0) {
        if (errno != EAGAIN) nk::throw_errno("send");
        std::cout << "send: EAGAIN, the kernel's buffer is full\n";
        break;
      }
      std::cout << "send: took " << taken << " of " << block.size() << " bytes\n";
    }

    std::cout << "-- the other side stops talking\n";
    if (::shutdown(theirs.get(), SHUT_WR) < 0) nk::throw_errno("shutdown");
    try_read(ours.get());
  } catch (const std::exception& problem) {
    std::cerr << "ready_or_not: " << problem.what() << "\n";
    return 1;
  }
}
```

The lines that matter:

- `look()` calls `poll()` with timeout 0: look, do not wait. A real program would wait here. It is the *only* place where it may.
- `try_read()` is the table from above, written as code.
- `::send()` in the third part is the plain call, not `send_all()`. It offers 150,000 bytes and prints how many the kernel accepted.
- `shutdown(theirs, SHUT_WR)` says "I have finished sending" without closing the descriptor. The other side then reads 0.

## Run it

```text
pi@sentinel:~/course/code $ cmake -S m13-epoll -B build/m13
pi@sentinel:~/course/code $ cmake --build build/m13 -j2
pi@sentinel:~/course/code $ ./build/m13/ready_or_not
-- one poll, two descriptors
button quiet, socket quiet
button READY, socket quiet
button READY, socket READY
-- reading without waiting
read: 5 bytes
read: EAGAIN (Resource temporarily unavailable)
-- writing without waiting, while nobody reads
send: took 150000 of 150000 bytes
send: took 73088 of 150000 bytes
send: EAGAIN, the kernel's buffer is full
-- the other side stops talking
read: 0, the other side has closed
```

Look at the third part. The second `send()` took 73,088 bytes of 150,000. That is a short write, as in module 01, and now it is an everyday event. Your Pi's numbers may differ. The kernel decides how much room a socket gets.

What do we do with the 76,912 bytes that were not taken? We cannot throw them away, and we must not wait. Keep that question. Lesson 5 answers it.

> **Pi 4B limit:** The kernel stores button events for us too, but only a few: 16 by default for one line, which is eight presses with their releases. When the store is full, each new event pushes out the oldest one. A program that is stuck in a blocking read for half a minute can lose presses. A program that never waits in the wrong place empties the store in time.

> **On the bench:** Predict first: what does the program do if you remove the line with `F_SETFL`? Try it. Copy the file, compile it, and run it. After `read: 5 bytes` it stands still, for ever. Ctrl-C ends it.

## Check yourself

1. `poll()` says that a socket is ready to read. Your buffer has 64 bytes, and `read()` returns 64. Is there more?

<details><summary>Answer</summary>You cannot know. Maybe exactly 64 bytes had arrived. Ask again: with a non-blocking socket that is safe, because the worst answer is <code>EAGAIN</code>. Or go back to <code>poll()</code>, which reports the socket again if something is left.</details>

2. Is `EAGAIN` from `send()` a reason to close the connection?

<details><summary>Answer</summary>No. The client is slower than we are, and the kernel's buffer for it is full. The connection is healthy. Try again when the socket is ready to write.</details>

3. Why does `fcntl()` get called twice?

<details><summary>Answer</summary><code>F_SETFL</code> replaces all flags. We read the old ones first and add our bit, so that none of the others is lost.</details>

## Recap

- `poll()` watches many descriptors of any kind in one call: buttons, sockets, keyboards.
- A non-blocking descriptor answers `EAGAIN` instead of waiting. That is a normal answer.
- A non-blocking `send()` may take only a part. The rest is our problem.

`poll()` wants the complete list of descriptors on every call. For two that is nothing, for hundreds it is work. The next lesson lets the kernel keep the list.
