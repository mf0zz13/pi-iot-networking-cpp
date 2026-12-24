# One slow client blocks everyone

**Where we are.** You have all the pieces of a correct server: claim a port, accept, talk, close, restart. The iterative server from lesson 2 is short, easy to understand, and right. This lesson shows you the price. You will feel it yourself, with a stopwatch.

## One counter, one queue

Picture a small post office with a single counter. While customers have their parcels ready, the queue moves. Then somebody reaches the counter, opens an empty bag, and starts looking for their purse. Nobody else is served. The clerk is not working hard. The clerk is *waiting*, and so is everybody else.

That is an iterative server. While it talks to client A, clients B and C stand in the kernel's queue. From lesson 1 you know that their `connect()` succeeds anyway. They can even send their request. Only the answer does not come.

```text
 time -->
 A   connected....(says nothing)..............hangs up
 B     connected, "hi" sent ...................... answer
 C          connected, "hi" sent .................... answer

 server  [ waiting in recv() for A          ][ B ][ C ]
```

The server is stuck inside one system call: `recv()` on A's descriptor. It cannot call `accept()`, and it cannot look at B, because a program with one line of execution can wait for only one thing at a time.

> **Key term — blocking call:** a system call that does not return until it has something to deliver. `accept()`, `recv()` and `connect()` all block by default. That is convenient with one partner, and a trap with two.

> **Pi 4B limit:** This is not a matter of speed. The Pi 4B has four cores, and during the whole wait all four are idle. Run `top` and see: your server uses 0 % of the processor. A faster computer would wait exactly as long.

## See it in C++

Two programs this time. The server echoes whatever it receives. Its green LED means "free", its yellow LED means "busy with somebody".

```cpp
// An echo server that serves one client at a time. Green LED: free. Yellow LED: busy.
//   one_at_a_time [port] [idle-seconds]      0 idle seconds = wait for ever
#include <netinet/in.h>
#include <sys/socket.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <span>
#include <string>

#include "nk/address.hpp"
#include "nk/bench.hpp"
#include "nk/error.hpp"
#include "nk/tcp.hpp"
#include "nk/unique_fd.hpp"

nk::UniqueFd open_listener(std::uint16_t port) {
  nk::UniqueFd listener(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!listener) nk::throw_errno("socket");
  const int on = 1;
  if (::setsockopt(listener.get(), SOL_SOCKET, SO_REUSEADDR, &on, sizeof on) < 0) {
    nk::throw_errno("SO_REUSEADDR");
  }
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_port = htons(port);
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (::bind(listener.get(), reinterpret_cast<const sockaddr*>(&address), sizeof address) < 0) {
    nk::throw_errno("bind");
  }
  if (::listen(listener.get(), 64) < 0) nk::throw_errno("listen");
  return listener;
}

// Sends everything back until the client hangs up.
void echo(int fd) {
  std::array<std::uint8_t, 512> buffer;
  while (true) {
    const std::size_t count = nk::recv_some(fd, buffer);   // everybody else waits HERE
    if (count == 0) return;
    nk::send_all(fd, std::span(buffer).first(count));
  }
}

int main(int argc, char** argv) {
  try {
    const auto port = static_cast<std::uint16_t>(argc > 1 ? std::stoi(argv[1]) : 5050);
    const std::chrono::seconds idle(argc > 2 ? std::stoi(argv[2]) : 0);
    nk::Bench bench = nk::open_bench();
    const nk::UniqueFd listener = open_listener(port);
    std::cout << "echo server on 127.0.0.1:" << port << std::endl;

    while (true) {
      bench.yellow->set(false);
      bench.green->set(true);

      nk::SocketAddress peer;
      peer.length = sizeof peer.storage;
      const nk::UniqueFd client(::accept4(listener.get(),
                                          reinterpret_cast<sockaddr*>(&peer.storage),
                                          &peer.length, SOCK_CLOEXEC));
      if (!client) nk::throw_errno("accept");

      bench.green->set(false);
      bench.yellow->set(true);
      std::cout << "serving " << peer.to_string() << std::endl;
      try {
        nk::set_io_timeout(client.get(), idle);
        echo(client.get());
        std::cout << "  it hung up" << std::endl;
      } catch (const std::exception& problem) {   // one bad client must not stop the server
        std::cout << "  dropped: " << problem.what() << std::endl;
      }
    }
  } catch (const std::exception& problem) {
    std::cerr << "one_at_a_time: " << problem.what() << "\n";
    return 1;
  }
}
```

The client connects, says "hi", and measures every step:

```cpp
// Connects, says "hi", and measures how long each part takes.
//   knock [host] [port]
#include <array>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>

#include "nk/bytes.hpp"
#include "nk/tcp.hpp"

int main(int argc, char** argv) {
  using Clock = std::chrono::steady_clock;
  const auto ms_since = [](Clock::time_point start) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count();
  };
  try {
    const std::string host = argc > 1 ? argv[1] : "127.0.0.1";
    const auto port = static_cast<std::uint16_t>(argc > 2 ? std::stoi(argv[2]) : 5050);

    const auto start = Clock::now();
    const nk::UniqueFd fd = nk::tcp_connect(host, port);
    std::cout << "connected after  " << ms_since(start) << " ms" << std::endl;
    nk::send_all(fd.get(), nk::as_bytes("hi\n"));
    std::cout << "sent after       " << ms_since(start) << " ms" << std::endl;

    std::array<std::uint8_t, 64> buffer;
    const std::size_t count = nk::recv_some(fd.get(), buffer);
    std::cout << (count > 0 ? "answered after   " : "hung up on after ") << ms_since(start)
              << " ms\n";
  } catch (const std::exception& problem) {
    std::cerr << "knock: " << problem.what() << "\n";
    return 1;
  }
}
```

The lines that matter:

- `echo()` returns only when the client hangs up. Until then the main loop does not come round to `accept4()` again. The comment marks the place where everybody waits.
- The inner `try` surrounds *one* client. If that conversation breaks, the server prints the reason and takes the next visitor. The outer `try` is for problems of the server itself, such as a port that is taken.
- `nk::set_io_timeout(client.get(), idle)` limits how long a silent client may block us. With 0, the default here, there is no limit.
- `steady_clock` is the right clock for measuring durations. The Pi's wall clock may jump when it gets the correct time from the network.

## Run it

You need three SSH windows. LED access works for members of the group `gpio`, and the user `pi` is one. Window 1:

```text
pi@sentinel:~/course/code $ ./build/m08/one_at_a_time
echo server on 127.0.0.1:5050
```

The green LED is on. Window 2, with nobody else there:

```text
pi@sentinel:~/course/code $ ./build/m08/knock
connected after  0 ms
sent after       0 ms
answered after   0 ms
```

Now be the customer with the empty bag. In window 3, connect and type nothing:

```text
$ nc 127.0.0.1 5050
```

The yellow LED is on. Knock again in window 2:

```text
pi@sentinel:~/course/code $ ./build/m08/knock
connected after  0 ms
sent after       0 ms
```

And there it stands. Look at the bench: yellow, steady. Count to seven, then press Ctrl-C in window 3. At that moment window 2 finishes:

```text
answered after   7497 ms
```

Read the three numbers again. Connecting took 0 ms and sending took 0 ms. From the client's side everything looked perfect. Only the answer was missing.

While `knock` hangs, a look at the kernel shows where its message is:

```text
$ ss -ltn 'sport = :5050'
State  Recv-Q Send-Q Local Address:Port Peer Address:Port
LISTEN 1      64         127.0.0.1:5050      0.0.0.0:*
$ ss -tn 'sport = :5050'
State Recv-Q Send-Q Local Address:Port Peer Address:Port
ESTAB 3      0          127.0.0.1:5050    127.0.0.1:41712
ESTAB 0      0          127.0.0.1:5050    127.0.0.1:41706
```

One connection is in the queue. Three bytes, `hi` and a newline, wait in its receive buffer on the server's side. They have arrived. The program has not looked.

## A timeout helps, a little

Give a silent client five seconds, then throw it out:

```text
pi@sentinel:~/course/code $ ./build/m08/one_at_a_time 5050 5
```

Repeat the experiment. Leave `nc` alone in window 3 and start `knock` right after it:

```text
connected after  0 ms
sent after       0 ms
answered after   4755 ms
```

Window 1 explains why:

```text
serving 127.0.0.1:50560
  dropped: recv: Resource temporarily unavailable
serving 127.0.0.1:50568
  it hung up
```

"Resource temporarily unavailable" is the text for `EAGAIN`, the timeout error from module 07. The server is no longer stuck for ever. Use such a limit in every server you write. But it does not solve the problem:

- The others still wait up to five seconds. With ten silent clients in front of you, that is fifty.
- A shorter limit throws out honest people who type slowly.
- The limit is per `recv()`, not per visit. A client that sends a little every three seconds never hits it. In a test run, five short lines, three seconds apart, held the next client up for 11.7 seconds, with the five-second limit in place.

> **Common mistake:** Raising the backlog when clients complain about slow answers. A longer queue lets more people wait. It does not make the counter faster.

The iterative server is not wrong, and it stays the right choice when every visit is short and you control all clients. A device that talks to a broker, a laptop and a button at once needs something better. There are two ways out, and you will build both:

| Way out | Idea | Module |
|---|---|---|
| more clerks | a thread for each conversation, so waiting in one does not stop the others | 12 |
| one clerk who never waits at a counter | ask the kernel which clients are ready, and serve only those | 13 |

> **On the bench:** Let the yellow LED be your stopwatch. Start the server without a limit, connect with a silent `nc`, and walk away from the keyboard for one minute. Every second of yellow is a second in which your device ignores the world.

## Check yourself

1. Client A is connected and silent. Client B runs `knock`. Which of B's three lines appear immediately?
<details><summary>Answer</summary>"connected" and "sent". The kernel does both without the server program. Only the answer needs the program.</details>

2. The idle limit is 5 s, and three silent clients are in front of you. What is the longest you wait?
<details><summary>Answer</summary>About 15 seconds: each of them is served in turn and dropped after 5. Longer if one of them sends a byte now and then.</details>

3. Would four times the processor speed help?
<details><summary>Answer</summary>No. The processor is idle all the time. The server waits for a person, not for a calculation.</details>

## Recap

- An iterative server can wait for only one client. All others get a connection, but no answer.
- A timeout limits the damage from silent clients and belongs in every server. It does not remove the problem.
- The cause is waiting, not lack of speed. Threads (module 12) and readiness (module 13) solve it.

Next, in the tutorial, you put all five lessons into one useful server: a temperature desk with LEDs and a button.
