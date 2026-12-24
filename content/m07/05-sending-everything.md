# Sending everything, and surviving a peer that left

**Where we are.** You can receive a stream correctly (lesson 3) and stop waiting (lesson 4). Since lesson 1 you have called `send` and ignored what it returned. This lesson shows two ways in which that goes wrong. One loses data. The other one ends your program.

## What send really does

Think of a post office with a counter. You hand over a parcel and get a receipt. The receipt says "we have it", not "your friend has opened it". And if the shelf behind the counter is full, the clerk takes three of your five parcels and gives the rest back.

`send` is the counter. It copies your bytes into a buffer in the kernel and returns how many it copied. Delivery happens later, in the background.

```text
 your program    kernel on the Pi     kernel of the peer
 +------+  send  +-------------+      +----------------+
 | data |------->| send buffer |=====>| receive buffer |
 +------+        +-------------+  ^   +----------------+
              ^                   |           |
   send() returns here         network      recv()
```

> **Key term — partial send:** a `send` that accepted fewer bytes than you offered. It is not an error. The return value tells you how many, and the rest is still your job.

If the peer stops reading, its buffer fills up. Then your kernel may not send any more, and your own buffer fills up too. After that, `send` waits for space.

When does a partial send happen? A plain `send` on your kind of socket normally waits until it could hand over everything. It comes back early when something ends the wait after a part was accepted: a timeout (`SO_SNDTIMEO`), or a signal. In module 13 you use sockets that never wait, and then partial sends are normal business. The remedy is the same every time, so we write it once and correctly.

## See it in C++, part 1: the loop

`m07-tcp-clients/demos/big_send.cpp` sends 8 MiB to a peer that will not read:

```cpp
// Sends 8 MiB and shows how much each send() really accepted.
//   big_send IP PORT
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>

#include <cerrno>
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

int main(int argc, char** argv) {
  if (argc != 3) {
    std::cerr << "usage: big_send IP PORT\n";
    return 2;
  }
  try {
    const nk::UniqueFd fd = connect_to(argv[1], std::stoi(argv[2]));
    const timeval two_seconds{2, 0};  // lesson 4, for the sending direction
    if (::setsockopt(fd.get(), SOL_SOCKET, SO_SNDTIMEO, &two_seconds, sizeof two_seconds) != 0) {
      nk::throw_errno("setsockopt");
    }

    const nk::Bytes data(8 * 1024 * 1024, 'x');
    nk::ByteView rest = data;  // the part that the kernel has not accepted yet
    for (int number = 1; !rest.empty(); ++number) {
      const ssize_t sent = ::send(fd.get(), rest.data(), rest.size(), MSG_NOSIGNAL);
      std::cout << "send #" << number << ": offered " << rest.size() << ", ";
      if (sent < 0) {
        if (errno != EAGAIN) nk::throw_errno("send");
        std::cout << "no room for 2 seconds, trying again\n";
        continue;
      }
      std::cout << "accepted " << sent << "\n";
      rest = rest.subspan(static_cast<std::size_t>(sent));  // step over what was accepted
    }
    std::cout << "the kernel has accepted all " << data.size() << " bytes\n";
  } catch (const std::exception& problem) {
    std::cerr << problem.what() << "\n";
    return 1;
  }
}
```

The lines that matter:

- `rest` is a view of the bytes the kernel has not accepted yet. A `ByteView` does not copy anything, so moving its start forward costs nothing.
- `rest = rest.subspan(sent)` steps over the accepted part. The next `send` starts exactly where the last one stopped.
- The loop ends when `rest` is empty, not when one `send` succeeded.
- `MSG_NOSIGNAL` is explained in part 2.

## Run it, part 1

`nc` should accept the connection but not read. Start it in terminal A and pause it with Ctrl-Z right away. `wc -c` counts what `nc` receives in the end:

```text
pi@sentinel:~ $ nc -l 5000 | wc -c
^Z
```

The connection still works, because the kernel answers calls even while the program is paused. In terminal B:

```text
pi@sentinel:~/course/code $ g++ -std=c++20 -Wall -Wextra -Inetkit/include \
    m07-tcp-clients/demos/big_send.cpp -o /tmp/big_send
pi@sentinel:~/course/code $ /tmp/big_send 127.0.0.1 5000
send #1: offered 8388608, accepted 3919467
send #2: offered 4469141, accepted 333312
send #3: offered 4135829, no room for 2 seconds, trying again
```

There it is. The first `send` took less than half and reported success. Did you notice the pauses? Each of these three calls took two seconds. The first two filled the free space at once, waited for more until the time was over, and then returned **what they had**. A `send` with a timeout gives -1 and `EAGAIN` only if it could not hand over a single byte.

Now type `fg` in terminal A, so that `nc` wakes up and reads:

```text
send #4: offered 4135829, accepted 4135829
the kernel has accepted all 8388608 bytes
```

Terminal A prints `8388608`. Nothing is missing. Without the loop, more than half of the data would be gone, and no error would have told you.

Repeat it without pressing Ctrl-Z:

```text
send #1: offered 8388608, accepted 8388608
the kernel has accepted all 8388608 bytes
```

With an attentive peer, one `send` is enough. This is why the missing loop survives so many tests.

> **Pi 4B limit:** Everything between "accepted" and "delivered" is in the Pi's memory. If somebody pulls the power plug, up to a few megabytes that `send` reported as accepted are gone. For readings that matter, a device waits for an answer from the other side before it forgets them. You build that in modules 17 and 20.

## Part 2: the peer that left

What if the other program has ended? Your first `send` after that still **succeeds**. The kernel copies the bytes and sends them off. The other machine answers "there is nobody here". Now your kernel knows, and the *next* `send` fails.

It fails in an unusual way. By default the kernel does not only return an error. It also sends your program the signal `SIGPIPE`, and the default reaction to that signal is to end the program. No exception, no message, no destructors.

That default is meant for commands connected by `|` in the terminal. If the reader has gone, the writer should stop too. For a device it is a disaster: one laptop that hangs up kills the whole program.

The remedy is a flag. With `MSG_NOSIGNAL`, `send` returns -1 with `errno` set to `EPIPE`, "Broken pipe", and nothing else happens. That is an ordinary error, and you already know how to handle those.

`m07-tcp-clients/demos/gone.cpp` lets you compare the two:

```cpp
// Sends one line per second. Stop the other side, and see what a send into nothing does.
//   gone IP PORT signal|error
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include <chrono>
#include <iostream>
#include <string>
#include <thread>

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

int main(int argc, char** argv) {
  if (argc != 4) {
    std::cerr << "usage: gone IP PORT signal|error\n";
    return 2;
  }
  const int flags = std::string(argv[3]) == "error" ? MSG_NOSIGNAL : 0;
  try {
    const nk::UniqueFd fd = connect_to(argv[1], std::stoi(argv[2]));
    for (int i = 1; i <= 30; ++i) {
      const std::string line = "line " + std::to_string(i) + "\n";
      if (::send(fd.get(), line.data(), line.size(), flags) < 0) nk::throw_errno("send");
      std::cout << "sent line " << i << std::endl;  // endl: show it at once
      std::this_thread::sleep_for(std::chrono::seconds(1));
    }
  } catch (const std::exception& problem) {
    std::cout << problem.what() << "\n";
    std::cout << "still alive, so we can clean up and try again later\n";
    return 1;
  }
}
```

## Run it, part 2

Terminal A: `nc -l 5000`. Terminal B, first without the flag. After the third line, press Ctrl-C in terminal A:

```text
pi@sentinel:~/course/code $ g++ -std=c++20 -Wall -Wextra -Inetkit/include \
    m07-tcp-clients/demos/gone.cpp -o /tmp/gone
pi@sentinel:~/course/code $ /tmp/gone 127.0.0.1 5000 signal
sent line 1
sent line 2
sent line 3
sent line 4
pi@sentinel:~/course/code $ echo $?
141
```

The program is gone. The `catch` block did not run. The exit code is the only trace: values above 128 mean "ended by signal number (code − 128)", and signal 13 is `SIGPIPE`.

Look at line 4 as well. It was sent *after* `nc` had ended, and `send` reported success.

The same with the flag, after starting `nc -l 5000` again:

```text
pi@sentinel:~/course/code $ /tmp/gone 127.0.0.1 5000 error
sent line 1
sent line 2
sent line 3
sent line 4
send: Broken pipe
still alive, so we can clean up and try again later
```

> **Common mistake:** Reading a successful `send` as "they got it". It means "my kernel has it". If you must know that a message arrived, the other side has to say so, in a message of its own.

## The errors of a connection, on one page

| `errno` | From | Meaning | Sensible reaction |
|---|---|---|---|
| `ECONNREFUSED` | `connect` | nobody listens on that port | try the next address, or later |
| `ETIMEDOUT` | mostly `connect` | no answer at all | try later |
| `EAGAIN` | `recv`, `send` | your timeout is over | your decision |
| `EINTR` | `recv`, `send` | a signal came in between | call again (`connect`: see lesson 4) |
| `EPIPE` | `send` | the connection is closed | close, connect again |
| `ECONNRESET` | `recv`, `send` | the other side cut the connection off | close, connect again |

`EPIPE` and `ECONNRESET` mean the same for your program: this connection is over. Which one you get depends on timing, so handle both.

What if you give up in the middle of a message, for example after `EAGAIN`? Then the first part is already in the stream, and nothing can take it back. If you send the whole message again on the same connection, the other side reads half a message followed by a complete one. So close the connection and start again on a new one.

> **On the bench:** A program that dies from `SIGPIPE` cannot switch on the red LED. In step 3 of the tutorial you watch that happen on your breadboard, and in step 4 you repair it.

## Check yourself

1. You offer 1000 bytes and `send` returns 600. What do you call next?

<details><summary>Answer</summary><code>send</code> again, starting at byte 600, with a size of 400. Repeating all 1000 bytes would put the first 600 into the stream twice.</details>

2. `send` returned 20 for a 20-byte message. Name two places where those bytes can be at that moment.

<details><summary>Answer</summary>In the send buffer of your own kernel, on the network, or in the receive buffer of the other kernel. It is not certain that the other program has seen them.</details>

3. A program ends without any message and `echo $?` prints 141. What do you check first?

<details><summary>Answer</summary>141 − 128 = 13, which is <code>SIGPIPE</code>. Look for a <code>send</code> without <code>MSG_NOSIGNAL</code>, or a <code>write</code> on a socket, which has no such flag.</details>

## Recap

- `send` hands bytes to the kernel, maybe not all of them. Loop until nothing is left.
- Accepted does not mean delivered, and not even that somebody is still there.
- Always pass `MSG_NOSIGNAL`, so that a lost peer is an error and not the end of your program.

You now have every piece of a reliable TCP client. In the tutorial you put them on the breadboard: the Pi reports its temperature to your laptop, and three LEDs tell you how the conversation is going.
