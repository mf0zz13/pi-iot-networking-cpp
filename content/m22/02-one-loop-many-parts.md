# One loop, many parts

**Where we are.** Lesson 1 gave you twelve requirements. In module 20 you ran `field_node`, a single file in which one class did everything. That worked, because it did not do much. Sentinel also serves a page, answers questions, talks to systemd and obeys. In one class, that would be a drawer full of loose cables.

## Cut where the knowledge ends

A kitchen in a restaurant works because the person who washes dishes does not need to know the recipes. A program is cut in the same way: not by size, but by *what a part has to know*.

| File | Knows | Does not know |
|---|---|---|
| `settings.hpp` | the file format and the limits | who uses the values |
| `outbox.hpp` | which readings are not confirmed yet | that there is a network |
| `uplink.hpp` | MQTT, TLS, the topics | when to try again |
| `status_page.hpp` | HTTP, JSON, HTML | where the facts come from |
| `beacon.hpp` | the discovery protocol | that there is a button |
| `device.hpp` | the state, and what follows what | how any of the parts works inside |

Test for a good cut: can you describe a file in one sentence without "and"? And can you test it without the others? The outbox plays a whole outage in microseconds in a test, because there is no network in it.

## The way of a reading

```text
 TMP102 --> measure() --> Stamper --> Outbox --> Uplink --> broker
              |            waits for   memory,     |          |
              |            the clock   then card   |          |
              v                          ^         |          |
          status page                    |   lost  |          |
                                         +---------+--PUBACK--+
```

The arrow back is the important one. A reading leaves the outbox only when the broker has confirmed it. `MqttClient` never repeats a message by itself; you learned that in module 17. So somebody has to keep the reading until PUBACK, and that is the outbox.

`device.hpp` draws these arrows. When something happens, a part calls a function that the device gave it. No part calls another part. If you want to know what follows a lost connection, there is one place to look.

## Who owns the LEDs?

Module 17 gave the LEDs to the commands. Module 20 gave them to the state. Both were right on their own, and in one program they fight. Such conflicts are typical for integration. No test of module 17 or 20 could find this one.

We need one rule, and it is this: **the state sets all three LEDs whenever it changes. Between two changes, a command may switch single LEDs.** So `red on` works while the device is online. If the connection breaks, red and yellow show the state, and after the return only green is on. The command is history.

The other possible rule, "commands win for ever", would let somebody switch the red LED off, and no fault would ever be seen again.

## The time budget

One thread, one loop, no locks. That was a good trade in module 13. The price: while one part waits, *everything* waits. Reading the sensor takes a few milliseconds. The one thing that really waits is `uplink.connect()`.

| Step | Limit |
|---|---|
| look up the broker's name | 2 s, set in the service unit; 4 s if a second name server or a search domain is tried as well |
| TCP, TLS handshake, CONNACK | 5 s together, but at least 1 s for each step |
| SUBACK | as long as CONNACK was allowed to take: up to 5 s more |
| longest attempt, all in all | about 14 s |

(A search domain is an ending such as `.lan`. Many routers hand one out, and the C library then tries the name with it, too.)

The third line is easy to miss. `MqttClient` remembers the limit that you gave to `connect()`, and uses it again for the answer to `subscribe()`. We tried it with a broker that sent CONNACK after 4.6 seconds and SUBACK never: the loop stood still for 9.6 seconds. If you add up a budget, look into the parts, and then measure.

Who has to live with these 14 seconds?

- The button and the page react late. Acceptable: this happens only while there is no broker.
- The watchdog. The unit in module 21 had `WatchdogSec=10`. A slow broker would get a healthy device killed. Sentinel gets `WatchdogSec=30`, so it reports every 15 seconds. In the worst case the last report is 15 seconds old when an attempt begins: 15 + 14 = 29. That fits, and not by much.
- `systemctl stop`. SIGTERM waits in the signalfd until the attempt is over. The goodbye takes about one second more. 14 + 1 = 15, and `TimeoutStopSec=20` leaves some room.
- The measurements. With an interval of 10 seconds, a reading comes a few seconds late, and in the very worst case one is skipped. With 1 second, many would not happen at all.

> **Common mistake:** Tuning these numbers one by one, each in its own file. They depend on each other. Write the sum down where you change them, as the comment in `units/capstone.conf` does.

## See it in C++

Does the loop really stand still? `demos/loop_stall.cpp` measures it: a heartbeat every 100 ms, and after one second an attempt to reach a broker that accepts us and then says nothing.

```cpp
// One thread means: while one part waits, all parts wait. How long? We measure it.
// A heartbeat ticks every 100 ms. After one second, a part connects to a server that says nothing.
//   loop_stall [LIMIT_MS]                  default: 1500
#include <sys/epoll.h>

#include <algorithm>
#include <chrono>
#include <iostream>
#include <memory>
#include <string>

#include "nk/connect.hpp"
#include "nk/event_loop.hpp"
#include "nk/mqtt.hpp"
#include "nk/stream.hpp"
#include "nk/tcp_server.hpp"
#include "nk/timer.hpp"

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using Ms = std::chrono::milliseconds;

int main(int argc, char** argv) {
  const Ms limit(argc > 1 ? std::stoi(argv[1]) : 1500);
  // The kernel accepts the connection for us. The program behind it never answers: a frozen broker.
  const nk::UniqueFd silent = nk::tcp_listen(0);

  nk::EventLoop loop;
  nk::TimerFd heartbeat, connect, end;
  Clock::time_point last = Clock::now();
  Ms longest = 0ms;
  loop.add(heartbeat.fd(), EPOLLIN, [&](std::uint32_t) {
    const std::uint64_t missed = heartbeat.acknowledge() - 1;
    const auto gap = std::chrono::duration_cast<Ms>(Clock::now() - last);
    last = Clock::now();
    longest = std::max(longest, gap);
    if (missed > 0) std::cout << "heartbeat after " << gap.count() << " ms, " << missed << " missed\n";
  });
  loop.add(connect.fd(), EPOLLIN, [&](std::uint32_t) {
    connect.acknowledge();
    std::cout << "connecting ..." << std::endl;
    try {
      auto fd = nk::tcp_connect_timeout("127.0.0.1", nk::local_port(silent.get()), limit);
      nk::MqttClient client(std::make_unique<nk::TcpStream>(std::move(fd)), {.client_id = "stall"});
      client.connect(limit);
    } catch (const std::exception& problem) {
      std::cout << "... " << problem.what() << std::endl;
    }
  });
  loop.add(end.fd(), EPOLLIN, [&](std::uint32_t) { loop.stop(); });

  heartbeat.arm(100ms, 100ms);
  connect.arm(1s);
  end.arm(1500ms + limit);
  loop.run();
  std::cout << "longest gap between two heartbeats: " << longest.count() << " ms\n";
}
```

- `silent` listens but never calls `accept`. The kernel completes the TCP handshake all the same, as you saw in module 08. So `connect` succeeds, and the wait begins at CONNACK.
- `acknowledge()` returns how often the timer has fired. More than 1 means that the loop was late. It costs nothing to look.

## Run it

```text
$ ./build/m22/loop_stall
connecting ...
... MQTT: broker did not send CONNACK
heartbeat after 1528 ms, 14 missed
longest gap between two heartbeats: 1528 ms
```

For 1.5 seconds this program was deaf: no signal, no button, no watchdog. The limit that you pass is the gap that you get.

Could we connect without blocking? Yes, with a second thread, or with a state for every step of the handshake. Both are more code and more ways to be wrong. A bounded gap that everybody knows is good enough for a thermometer. For a motor controller it would not be.

> **Pi 4B limit:** Linux on the Pi is not a real-time system, so even an idle loop is sometimes late by a few milliseconds. We never build on exact timing. Every timer in Sentinel has room of at least a second.

> **On the bench:** Run `loop_stall 5000` and press Ctrl-C while it is connecting. It ends at once, because this demo has no `SignalFd`. Sentinel has one, so it will end a few seconds later, but with its readings saved. Which one do you want on the wall?

## Check yourself

1. The status page should show how many readings are waiting. May `status_page.hpp` include `outbox.hpp`?

<details><summary>Answer</summary>It could, but then the page would know a second part. In our design the device gives the page a function that returns a <code>Snapshot</code>, a struct of plain values. The page can be tested with invented numbers.</details>

2. Somebody sets <code>WatchdogSec=8</code> "to be on the safe side". What happens when the broker is frozen?

<details><summary>Answer</summary>An attempt may take up to 14 seconds. systemd kills a device that is only waiting, again and again, and after three times the rollback of module 21 blames the release.</details>

3. Why does the outbox keep a reading that has already been sent?

<details><summary>Answer</summary>Sent is not confirmed. If the connection breaks before PUBACK, nobody knows whether the reading arrived, and only the outbox can send it again.</details>

## Recap

- Cut by knowledge: each file has one topic, and only `device.hpp` knows the others.
- Conflicts between modules need a rule. For the LEDs, the state wins at every change.
- One loop means one time budget. The longest attempt decides the watchdog and the stop time.

The drawing is finished. If you build all of it and start it at the end, you will search for days. Next comes an order in which it always runs.
