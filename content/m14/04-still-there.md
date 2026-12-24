# Is anybody still there? Heartbeats and keepalive

**Where we are.** Module 13 ended with an open question: a client whose battery dies stays connected for ever, because no event ever comes. Now you have a timer in the loop. In this lesson you learn why TCP does not notice by itself, and what to do about it.

## A silent phone line

You are on the phone, and it has been quiet for a while. Is the other person thinking, or has the line gone dead? Silence sounds the same either way. So you ask: "Are you still there?"

A TCP connection is quiet in the same way. If nobody has anything to say, no packets travel. The "connection" is only an entry in a table on each of the two machines. If one of them disappears without a goodbye, the other one keeps its entry.

> **Key term — half-open connection:** a connection that exists on one side only. The other machine has lost power, or the path to it is gone, and no packet has told us.

What does the other side learn in each case?

| What happens to the peer | What arrives here |
|---|---|
| it calls `close`, or the program crashes | an end mark: `recv` returns 0. The peer's *kernel* tidies up |
| its cable is pulled, its power fails | nothing |
| its Wi-Fi drops out for an hour | nothing |
| the program hangs, or is frozen | nothing, and its kernel still answers for it |

The first row is what you see on your desk. The other three are what a device sees in the field.

## Two tools

**The kernel can ask.** It is called keepalive.

> **Key term — TCP keepalive:** when a connection has been silent for a while, the kernel sends a tiny probe. The other *kernel* answers it. If several probes in a row get no answer, the connection is declared dead, and `recv` fails with `ETIMEDOUT`.

It is off by default. When you switch it on with `SO_KEEPALIVE`, Linux waits **two hours** before the first probe. So you set the times yourself, with three more options:

| Option | Meaning | `netkit` default |
|---|---|---|
| `TCP_KEEPIDLE` | seconds of silence before the first probe | 30 |
| `TCP_KEEPINTVL` | seconds between probes | 10 |
| `TCP_KEEPCNT` | probes without an answer until we give up | 3 |

That makes 30 + 3 × 10 = 60 seconds.

**Your program can ask.** That is a heartbeat.

> **Key term — heartbeat:** a small message that a program sends at regular intervals to show, or to find out, that both programs are alive. The peer *program* must answer it.

The difference is who answers:

```text
   our program  ----- heartbeat ---->  their program
       |        <------ answer ------       |
       |                                    |
   our kernel   ----- keepalive ---->  their kernel
                <------ answer ------
```

If their program hangs, their kernel still answers every keepalive probe politely. Only a heartbeat reaches the program itself. That is why a device needs heartbeats, and keepalive is the second net below them.

There is a second reason. Keepalive only probes a *silent* line. If you have just sent something that was not confirmed, the kernel repeats that data instead, and it does so for about 15 minutes before it gives up.

## Our heartbeat protocol

SNP from module 09 already has the frames we need: Ping and Pong. We borrow **only the frames**. The conversation is a different and much smaller one, because the roles are turned round: here the device is the one who calls. (Module 06 showed why: a home router lets connections out, but not in.)

1. The caller sends a Ping about every second.
2. The desk answers each Ping with a Pong.
3. Any whole frame counts as a sign of life.
4. Whoever has heard nothing for too long hangs up.

How long is "too long"? One missing answer proves nothing. A packet may have been lost and repeated. Three in a row are a pattern. With a tick every second, our limit is **3.5 seconds**. Why not 3? At the third tick the silence is almost exactly 3 seconds, a hair more or a hair less. Which of the two depends on microseconds. A limit halfway between two ticks always gives the same answer.

## See it in C++

`demos/still_there.cpp` is a device that asks, and gives up after three missing answers:

```cpp
// Sends a heartbeat every second and gives up when three answers in a row are missing.
//   still_there HOST PORT
#include <sys/timerfd.h>
#include <unistd.h>

#include <chrono>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <memory>
#include <string>

#include "nk/connection.hpp"
#include "nk/event_loop.hpp"
#include "nk/framing.hpp"
#include "nk/tcp.hpp"

using Clock = std::chrono::steady_clock;
constexpr std::chrono::milliseconds kSilenceLimit{3500};   // between the 3rd tick and the 4th

nk::UniqueFd every_second() {   // the timer from lesson 1
  nk::UniqueFd timer(::timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC));
  if (!timer) nk::throw_errno("timerfd_create");
  itimerspec setting{};
  setting.it_value.tv_sec = 1;
  setting.it_interval.tv_sec = 1;
  if (::timerfd_settime(timer.get(), 0, &setting, nullptr) < 0) nk::throw_errno("timerfd_settime");
  return timer;
}

int main(int argc, char** argv) {
  if (argc != 3) {
    std::cerr << "usage: still_there HOST PORT\n";
    return 2;
  }
  try {
    nk::EventLoop loop;
    nk::FrameDecoder decoder;
    auto last_heard = Clock::now();   // connecting counts as the first sign of life

    const auto peer = nk::Connection::create(
        loop, nk::tcp_connect(argv[1], static_cast<std::uint16_t>(std::stoi(argv[2]))),
        [&](nk::Connection&, nk::ByteView data) {
          decoder.feed(data);
          while (decoder.next()) last_heard = Clock::now();   // any whole message will do
        },
        [&](nk::Connection&) {
          std::cout << "connection closed" << std::endl;
          loop.stop();
        });
    std::cout << "connected" << std::endl;

    const nk::UniqueFd timer = every_second();
    loop.add(timer.get(), EPOLLIN, [&](std::uint32_t) {
      std::uint64_t expirations = 0;
      if (::read(timer.get(), &expirations, sizeof expirations) < 0) nk::throw_errno("read timer");

      const std::chrono::duration<double> silence = Clock::now() - last_heard;
      std::cout << "last sign of life " << std::fixed << std::setprecision(1) << silence.count()
                << " s ago" << std::endl;
      if (silence > kSilenceLimit) {
        std::cout << "silent for too long: ";
        return peer->close();   // calls the close handler above
      }
      peer->send(nk::encode_frame({nk::MsgType::Ping, {}}));
    });
    loop.run();
    return 1;   // the only way out is losing the peer
  } catch (const std::exception& problem) {
    std::cerr << problem.what() << "\n";
    return 1;
  }
}
```

- `last_heard` is the only state. The data handler sets it, the timer handler looks at it.
- The check comes before the next Ping. If the peer is dead, there is no point in sending.
- The timer handler does not react to a failed `send`. `Connection` notices that and calls the close handler.
- `peer->close()` runs the close handler, and that stops the loop. There is one place for "the peer is gone", whoever noticed it.

## Run it

The other end is `pong_desk`: a plain server from module 08 that answers each Ping. Start it in a second SSH window and then freeze it with Ctrl-Z after a few seconds:

```text
pi@sentinel:~/course/code $ ./build/m14/pong_desk
waiting on port 5140
visitor 127.0.0.1:51250
ping answered
ping answered
ping answered
^Z
[1]+  Stopped                 ./build/m14/pong_desk
```

In the first window:

```text
pi@sentinel:~/course/code $ ./build/m14/still_there 127.0.0.1 5140
connected
last sign of life 1.0 s ago
last sign of life 1.0 s ago
last sign of life 1.0 s ago
last sign of life 1.0 s ago
last sign of life 2.0 s ago
last sign of life 3.0 s ago
last sign of life 4.0 s ago
silent for too long: connection closed
```

One second is the normal value: the answer to the last Ping came right after it, one tick ago. Then it grows. At 4.0 the limit is passed.

Does keepalive see the frozen desk? `demos/quiet_line.cpp` only listens, with keepalive set to 5 seconds, 2 seconds and 3 probes. These are the lines that matter:

```cpp
    set_option(fd.get(), IPPROTO_TCP, TCP_KEEPIDLE, 5);    // first probe after 5 s of silence
    set_option(fd.get(), IPPROTO_TCP, TCP_KEEPINTVL, 2);   // then one every 2 s
    set_option(fd.get(), IPPROTO_TCP, TCP_KEEPCNT, 3);     // 3 without an answer: give up
    set_option(fd.get(), SOL_SOCKET, SO_KEEPALIVE, 1);     // and switch the whole thing on
```

We ran it in a small practice network and did two experiments. First we froze the desk. After 25 seconds `quiet_line` was still waiting happily, because the frozen program's kernel answered every probe. Then we pulled the peer's cable instead:

```text
connected, listening
after 11 s: recv: Connection timed out
```

5 + 3 × 2 = 11. And what did the *other* side, without keepalive, think about it? Its `ss -tn` still said:

```text
State Recv-Q Send-Q Local Address:Port Peer Address:Port
ESTAB 0      0       192.168.1.23:5140 192.168.1.50:48132
```

`ESTAB`, established, to a partner that had long hung up. That is a half-open connection, in one line.

> **Pi 4B limit:** Each half-open connection costs a descriptor, and a process normally may have 1024 (`ulimit -n`, module 02). A server that never checks loses one with every battery that dies. It works for weeks, and then nobody can connect any more.

> **On the bench:** Watch the kernel's timers. Run `still_there`, and in another window `ss -tno | grep 5140`. The `-o` shows the timer of each connection. Do it once in normal operation and once while the desk is frozen.

## Check yourself

1. A sensor program crashes with a segmentation fault. The machine keeps running. How does its peer find out?

<details><summary>Answer</summary>The kernel closes the descriptors of the dead process, and that sends the end mark. The peer's <code>recv</code> returns 0 at once. No heartbeat is needed for this case.</details>

2. The peer program is caught in an endless loop. You use only keepalive. When do you notice?

<details><summary>Answer</summary>Never. The peer's kernel answers the probes. Only a heartbeat that the program itself must answer finds this.</details>

3. Ticks come every 2 seconds, and you want to hang up as soon as two answers in a row are missing. Which limit do you choose?

<details><summary>Answer</summary>5 seconds. The silence is 2 s at a normal tick, 4 s when one answer is missing and 6 s when two are missing. 5 lies between the last two. A limit of exactly 4 or 6 would sometimes strike and sometimes not.</details>

## Recap

- TCP does not report a peer that vanishes. Silence looks the same as "nothing to say".
- Keepalive asks the other kernel. A heartbeat asks the other program.
- Put the limit between two ticks, and allow a few missing answers.

Now your device knows when a connection is dead. The obvious next step is to connect again at once. With one device that is fine. With a thousand it is an attack.
