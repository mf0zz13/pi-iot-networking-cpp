# One silent client

**Where we are.** You can build a server that opens its door, serves one visitor after the other, survives the rude ones and restarts at once. It is short and correct. In this lesson you measure what "one after the other" costs, with a stopwatch.

## One counter

A small post office has one counter. As long as everybody has their parcel ready, the queue moves. Then somebody steps up, opens a large bag, and begins to look for their purse. Nobody behind them is served. And the clerk? The clerk isn't working hard. The clerk is **waiting**, like everybody else.

> **Key term — iterative server:** a server that finishes with one visitor before it calls in the next. All servers in this module are of this kind.

> **Key term — blocking call:** a system call that doesn't return until it has something for you. `accept4`, `recv` and `connect` do that, unless you tell them otherwise.

With one partner that is comfortable. With two it is a trap. While your program stands in `recv` for visitor A, it can't call `accept4`, and it can't look at B:

```text
 time ----------------------------------------------->
 A   connects .... says nothing .............. hangs up
 B      connects, says "hi" ........................ answer
 
 server  [        in recv(), waiting for A        ][ B ]
```

B notices nothing at first. You know why: the kernel lets B in and keeps the `hi` (lesson 3). Only the answer doesn't come.

## See it in C++

Two programs. The server sends everything back and shows on the breadboard what it is doing: green means free, yellow means busy with somebody. `demos/one_at_a_time.cpp`:

```cpp
// Sends everything back, to one visitor at a time. Green LED: free. Yellow LED: busy.
//   one_at_a_time PORT [IDLE_SECONDS]    without the second number it waits for ever
#include <sys/socket.h>

#include <array>
#include <chrono>
#include <exception>
#include <iostream>
#include <span>

#include "door.hpp"
#include "nk/address.hpp"
#include "nk/bench.hpp"
#include "nk/tcp.hpp"

// Returns when the visitor hangs up.
void echo(int fd) {
  std::array<std::uint8_t, 512> buffer;
  while (const std::size_t count = nk::recv_some(fd, buffer)) {   // everybody else waits HERE
    nk::send_all(fd, std::span(buffer).first(count));
  }
}

int main(int argc, char** argv) {
  if (argc != 2 && argc != 3) {
    std::cerr << "usage: one_at_a_time PORT [IDLE_SECONDS]\n";
    return 2;
  }
  try {
    const std::chrono::seconds idle(argc == 3 ? parse_number(argv[2], 1, 3600) : 0);   // 0: no limit
    nk::Bench bench = nk::open_bench();
    const nk::UniqueFd door = open_door("127.0.0.1", argv[1]);
    std::cout << "open" << std::endl;

    while (true) {
      bench.yellow->set(false);
      bench.green->set(true);
      nk::SocketAddress peer;
      peer.length = sizeof peer.storage;
      const nk::UniqueFd visitor(::accept4(door.get(), reinterpret_cast<sockaddr*>(&peer.storage),
                                           &peer.length, SOCK_CLOEXEC));
      if (!visitor) nk::throw_errno("accept");
      bench.green->set(false);
      bench.yellow->set(true);

      std::cout << "serving " << peer.to_string() << std::endl;
      try {
        nk::set_io_timeout(visitor.get(), idle);
        echo(visitor.get());
        std::cout << "  has finished" << std::endl;
      } catch (const std::exception& problem) {
        std::cout << "  dropped: " << problem.what() << std::endl;
      }
    }
  } catch (const std::exception& problem) {
    std::cerr << "one_at_a_time: " << problem.what() << "\n";
    return 1;
  }
}
```

And `demos/knock.cpp` is a visitor with a stopwatch:

```cpp
// Connects, says "hi", and measures how long each part takes.
//   knock HOST PORT            for example: knock 127.0.0.1 5050
#include <array>
#include <chrono>
#include <cstdint>
#include <exception>
#include <iostream>

#include "door.hpp"   // for parse_number
#include "nk/bytes.hpp"
#include "nk/tcp.hpp"

int main(int argc, char** argv) {
  if (argc != 3) {
    std::cerr << "usage: knock HOST PORT\n";
    return 2;
  }
  using Clock = std::chrono::steady_clock;
  const auto ms_since = [](Clock::time_point start) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count();
  };
  try {
    const auto port = static_cast<std::uint16_t>(parse_number(argv[2], 1, 65535));
    const auto start = Clock::now();
    const nk::UniqueFd fd = nk::tcp_connect(argv[1], port);
    std::cout << "connected after " << ms_since(start) << " ms" << std::endl;
    nk::send_all(fd.get(), nk::as_bytes("hi\n"));
    std::cout << "sent after " << ms_since(start) << " ms" << std::endl;

    std::array<std::uint8_t, 64> buffer;
    const std::size_t count = nk::recv_some(fd.get(), buffer);
    std::cout << (count > 0 ? "answered after " : "hung up on after ") << ms_since(start) << " ms\n";
  } catch (const std::exception& problem) {
    std::cerr << "knock: " << problem.what() << "\n";
    return 1;
  }
}
```

- The comment in `echo` marks the place where everybody else waits. It is a single line.
- The second argument of the server is a time limit. We leave it out today, and then there is none. Lesson 11 uses it.
- `knock` prints the time after each step, so that you see *which* step is the slow one.

## Run it

You need three windows. The server is in A. With the breadboard, leave out `NK_SIM=1`: then the LEDs shine, and the lines in brackets don't appear.

```text
pi@sentinel:~/course/code $ NK_SIM=1 ./build/m08/one_at_a_time 5050
open
[green] ON
```

In B you knock, and nobody else is there:

```text
$ ./build/m08/knock 127.0.0.1 5050
connected after 0 ms
sent after 0 ms
answered after 0 ms
```

Now be the customer with the large bag. In C, connect and type nothing:

```text
$ nc 127.0.0.1 5050
```

Yellow is on. Knock again in B:

```text
$ ./build/m08/knock 127.0.0.1 5050
connected after 0 ms
sent after 0 ms
```

And there it stands. Count to seven, then press Ctrl-C in C. The server's `recv` returns 0, `echo` is finished, and the loop calls `accept4` again. In the same moment B goes on:

```text
answered after 7006 ms
```

Compare the three times. Connecting took 0 ms, and so did sending. For the client everything looks perfect, except that it gets no answer. If you were the user of that client, you would say "the network is slow today".

The network is fine. While `knock` was waiting, the kernel showed where its message was:

```text
$ ss -tln 'sport = :5050'
State  Recv-Q Send-Q Local Address:Port Peer Address:Port
LISTEN 1      64         127.0.0.1:5050      0.0.0.0:*
$ ss -tn 'sport = :5050'
State Recv-Q Send-Q Local Address:Port  Peer Address:Port
ESTAB 3      0          127.0.0.1:5050    127.0.0.1:52558
ESTAB 0      0          127.0.0.1:5050    127.0.0.1:52544
```

One visitor sits on the bench. Three bytes, `hi` and the newline, have arrived and lie there. The other line is the silent one, at the desk.

```visual
file: one-counter.html
caption: Step 4 is the one to watch. What moves in these seven seconds, and who is working?
text: At the top are the visitors: A is an nc that says nothing, and B is knock, with its three times "connected", "sent" and "answered". Below them is the kernel's queue, with a place for a waiting visitor and one for bytes that have arrived. Below that is the server with its desk, the call in which it stands, and its LEDs: green for free, yellow for busy. At the bottom are a clock and the load of the processor.
  At the start the server stands in accept4, and green is on.
  Step 1: A connects and gets the desk. The server stands in recv for A. Green goes off, yellow comes on.
  Step 2: B connects. The kernel lets B in by itself, after 0 ms, and B sits in the queue.
  Step 3: B sends "hi" and a newline. The 3 bytes lie in the kernel. "sent" says 0 ms, and now B waits for the answer.
  Step 4: seven seconds go by, and nothing else changes. The processor is at 0 %.
  Step 5: A hangs up. Only now B gets the desk, and the server stands in recv for B.
  Step 6: the answer reaches B after 7006 ms.
  The server wasn't slow, and neither was the network. The server was waiting for A. The picture is a simulation of the run above.
```

> **Pi 4B limit:** This is not a matter of speed. The Pi 4B has four cores, and during these seven seconds all four were idle. Look at it with `top`: the server takes 0 % of the processor. A machine that is ten times faster waits exactly as long.

> **Common mistake:** Making the queue longer when users complain about slow answers. With `listen(fd, 1000)` more people may sit on the bench. The counter doesn't get any faster.

> **On the bench:** Let the yellow LED be your stopwatch. Start the server without `NK_SIM=1`, connect with a silent `nc`, and take your hands off the keyboard for a minute. As long as yellow is on, your device hears nobody else. Then imagine that the next one in the queue wanted to say "heating off".

## Check yourself

1. A is connected and silent. B runs `knock`. Which of B's three lines appear at once?

<details><summary>Answer</summary>"connected" and "sent". Both are done by the kernel, without the server program. Only the answer needs the program.</details>

2. The server is at the desk with A, and A is typing busily. Is B any better off than with a silent A?

<details><summary>Answer</summary>No. B's turn comes when A <em>leaves</em>, whatever A does until then. The program looks only at the socket in its <code>recv</code>.</details>

3. Is an iterative server always a mistake?

<details><summary>Answer</summary>No. If each visit is short and you know all the clients, it is the simplest thing that works. The trouble begins with visitors who stay.</details>

## Recap

- An iterative server can wait for one visitor only. All the others are connected and get no answer.
- From outside it looks like a slow network. `ss` shows that the bytes have arrived.
- The cause is waiting, and not a lack of speed.

You already know a remedy against silence: a time limit. How far does it carry?
