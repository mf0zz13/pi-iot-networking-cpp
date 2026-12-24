# Tutorial: pulse_desk, the desk that knows who is alive

You are going to build `pulse_desk`. Devices connect to it and send a Ping every second. The desk answers, and it keeps track of who has fallen silent:

| LED | Meaning |
|---|---|
| green | every node was heard from in the last 2.5 seconds |
| yellow | at least one node is late |
| red | a node was given up; press the button to clear the alarm |

This is the *other* side of the lab. There you will write the headers for a node that never gives up. Its counterpart is the program you build now.

You need the circuit from module 03 (red GPIO17, yellow GPIO27, green GPIO22, button GPIO23), two SSH windows and about 40 minutes. No `sudo`. The devices are played by `still_there` from lesson 4.

**Without the breadboard:** put `NK_SIM=1` in front of the command, and the LEDs become lines of text, as in the outputs below. The fake button cannot be pressed here, so in the simulation red stays on.

## Step 1: A desk with a clock

**Goal:** an event loop with one guest, a timer.

Create `pulse_desk.cpp` in your `~/bench` folder:

```cpp
#include <sys/signalfd.h>
#include <sys/timerfd.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "nk/bench.hpp"
#include "nk/connection.hpp"
#include "nk/event_loop.hpp"
#include "nk/framing.hpp"
#include "nk/tcp_server.hpp"

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

nk::UniqueFd every_second() {
  nk::UniqueFd timer(::timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC));
  if (!timer) nk::throw_errno("timerfd_create");
  itimerspec setting{};
  setting.it_value.tv_sec = 1;
  setting.it_interval.tv_sec = 1;
  if (::timerfd_settime(timer.get(), 0, &setting, nullptr) < 0) nk::throw_errno("timerfd_settime");
  return timer;
}

int run(std::uint16_t port, const std::string& address) {
  nk::EventLoop loop;

  // PLACE A: visitors

  const nk::UniqueFd timer = every_second();
  loop.add(timer.get(), EPOLLIN, [&](std::uint32_t) {
    std::uint64_t expirations = 0;
    if (::read(timer.get(), &expirations, sizeof expirations) < 0) nk::throw_errno("read timer");
    // PLACE B: look after the nodes
    std::cout << "tick" << std::endl;
  });

  // PLACE C: the button

  std::cout << "desk for " << address << ":" << port << std::endl;
  loop.run();
  return 0;
}

int main(int argc, char** argv) {
  try {
    return run(static_cast<std::uint16_t>(argc > 1 ? std::stoi(argv[1]) : 5140),
               argc > 2 ? argv[2] : "127.0.0.1");
  } catch (const std::exception& problem) {
    std::cerr << "pulse_desk: " << problem.what() << "\n";
    return 1;
  }
}
```

**Run it:**

```text
pi@sentinel:~/bench $ g++ -std=c++20 -Wall -Wextra -g \
    -I ~/course/code/netkit/include pulse_desk.cpp -o pulse_desk
pi@sentinel:~/bench $ ./pulse_desk
desk for 127.0.0.1:5140
tick
tick
tick
^C
```

**Why.** The timer is an ordinary guest of the loop. Its handler reads the 8 bytes first. Take that `read` out for a moment, and the ticks race across the screen: the descriptor stays readable, and the loop spins. Put it back.

All the includes are there already, so you need not come back to the top of the file.

## Step 2: Leave politely

**Goal:** Ctrl-C and `kill` end the program in an orderly way, with the LEDs off.

Add this function below `every_second`:

```cpp
nk::UniqueFd stop_requests() {
  sigset_t wanted;
  sigemptyset(&wanted);
  sigaddset(&wanted, SIGINT);
  sigaddset(&wanted, SIGTERM);
  errno = ::pthread_sigmask(SIG_BLOCK, &wanted, nullptr);
  if (errno != 0) nk::throw_errno("pthread_sigmask");
  nk::UniqueFd signals(::signalfd(-1, &wanted, SFD_NONBLOCK | SFD_CLOEXEC));
  if (!signals) nk::throw_errno("signalfd");
  return signals;
}
```

Replace the line `nk::EventLoop loop;` at the top of `run` with:

```cpp
  const nk::UniqueFd signals = stop_requests();   // before everything else
  const nk::Bench bench = nk::open_bench();
  const nk::UniqueFd listener = nk::tcp_listen(port, address);
  nk::EventLoop loop;

  loop.add(signals.get(), EPOLLIN, [&](std::uint32_t) {
    signalfd_siginfo info{};
    if (::read(signals.get(), &info, sizeof info) < 0) nk::throw_errno("read signalfd");
    std::cout << "stopping: " << ::strsignal(static_cast<int>(info.ssi_signo)) << std::endl;
    loop.stop();
  });
```

And at the end of `run`, replace everything from `std::cout << "desk for "` on with:

```cpp
  std::cout << "desk open on port " << nk::local_port(listener.get()) << std::endl;
  loop.run();

  bench.red->set(false);
  bench.yellow->set(false);
  bench.green->set(false);
  std::cout << "desk closed, LEDs off" << std::endl;
  return 0;
}
```

**Run it** and press Ctrl-C after two ticks:

```text
desk open on port 5140
tick
tick
^Cstopping: Interrupt
desk closed, LEDs off
```

**Why.** `stop_requests()` comes first, before `open_bench()` and everything else. This program has no threads, but a library might start one without telling you. First is a safe habit.

The handler says `stop()` and nothing more. If you add another reason to stop later, it uses the same exit and gets the same cleanup.

## Step 3: Let nodes in and answer them

**Goal:** nodes connect, and every Ping gets a Pong.

Above `run`, add what the desk remembers about a node:

```cpp
constexpr std::size_t kMaxNodes = 100;

struct Node {
  std::shared_ptr<nk::Connection> connection;
  std::string name;
  Clock::time_point last_heard;
  nk::FrameDecoder decoder;
};
```

Replace the comment `// PLACE A: visitors` with:

```cpp
  std::map<int, Node> nodes;   // the key is the descriptor of the connection

  const auto on_data = [&](nk::Connection& connection, nk::ByteView data) {
    Node& node = nodes.at(connection.fd());
    try {
      node.decoder.feed(data);
      while (const auto frame = node.decoder.next()) {
        node.last_heard = Clock::now();   // any whole frame is a sign of life
        if (frame->type == nk::MsgType::Ping) {
          connection.send(nk::encode_frame({nk::MsgType::Pong, frame->payload}));
        }
      }
    } catch (const nk::ParseError& problem) {
      std::cout << node.name << " talks nonsense: " << problem.what() << std::endl;
      connection.close();
    }
  };
  const auto on_close = [&](nk::Connection& connection) {
    std::cout << nodes.at(connection.fd()).name << " is gone" << std::endl;
    nodes.erase(connection.fd());
  };

  nk::set_nonblocking(listener.get());
  loop.add(listener.get(), EPOLLIN, [&](std::uint32_t) {
    try {
      nk::Accepted visitor = nk::tcp_accept(listener.get());
      if (nodes.size() >= kMaxNodes) return;   // `visitor` goes out of scope: closed
      const auto connection =
          nk::Connection::create(loop, std::move(visitor.fd), on_data, on_close);
      const std::string name = visitor.peer.to_string();
      nodes.emplace(connection->fd(), Node{connection, name, Clock::now(), {}});
      std::cout << name << " is here" << std::endl;
    } catch (const std::system_error& problem) {
      if (problem.code().value() != EAGAIN) throw;   // the visitor left before we looked
    }
  });
```

**Run it.** Start the desk. In the second window start a node, and stop it with Ctrl-C after three seconds:

```text
pi@sentinel:~/course/code $ ./build/m14/still_there 127.0.0.1 5140
connected
last sign of life 1.0 s ago
last sign of life 1.0 s ago
^C
```

The desk says, between its ticks:

```text
127.0.0.1:46216 is here
tick
tick
tick
127.0.0.1:46216 is gone
```

**Why.** The skeleton is the server from module 13: a listener in the loop, a `Connection` for each visitor, and a map that remembers them. The Ping frames and the `ParseError` are from module 09. New in this module is one line, `node.last_heard = Clock::now();`. It uses the monotonic clock, so a jump of the date does not declare everybody dead.

A fresh node gets the current time as its first "last heard". Without that, `last_heard` would be zero, the moment of booting, and every new node would look as if it had been silent for days.

And note what "is gone" already covers: `still_there` was killed by Ctrl-C without any cleanup, and still we learned of it at once. Its kernel closed the connection.

## Step 4: Notice silence

**Goal:** yellow for a late node, red and a hang-up for a lost one.

Next to `kMaxNodes`, add the two limits:

```cpp
constexpr auto kLate = 2500ms;   // both limits lie between two ticks, never on one
constexpr auto kLost = 5500ms;
```

Replace the comment `// PLACE B` and the `tick` line below it with:

```cpp
    std::vector<std::shared_ptr<nk::Connection>> lost;
    bool somebody_is_late = false;
    for (const auto& [fd, node] : nodes) {
      const auto silence = Clock::now() - node.last_heard;
      if (silence > kLost) {
        std::cout << node.name << " has been silent for too long" << std::endl;
        lost.push_back(node.connection);
      } else if (silence > kLate) {
        somebody_is_late = true;
      }
    }
    for (const auto& connection : lost) {   // not above: close() erases from the map
      bench.red->set(true);
      connection->close();
    }
    bench.yellow->set(somebody_is_late);
    bench.green->set(!nodes.empty() && !somebody_is_late);
```

**Run it.** Start the desk and a node. Wait for green, then freeze the node with **Ctrl-Z**:

```text
desk open on port 5140
127.0.0.1:46912 is here
[green] ON
[yellow] ON
[green] off
127.0.0.1:46912 has been silent for too long
[red] ON
127.0.0.1:46912 is gone
[yellow] off
```

Now wake the node up with `fg`:

```text
last sign of life 8.1 s ago
silent for too long: connection closed
```

**Why.** Three decisions are in this code.

- **Two loops.** `close()` calls `on_close`, and that erases from `nodes`. If you do this inside the first loop, you pull out the entry you are standing on. So collect first, close afterwards. The `shared_ptr` in `lost` keeps the connection alive until you are done.
- **Two limits.** Yellow is a warning and changes nothing. Red has a consequence. One lost packet should not cost a connection, but you may want to see it.
- **Red is not switched off here.** The node is gone, and in a second everything else would look healthy again. An alarm that disappears by itself is an alarm that nobody has seen.

The node came to the same conclusion as the desk, without asking. It had heard nothing for 8.1 seconds either. Each side needs its own clock, because in a real failure they cannot talk about it.

## Step 5: The button clears the alarm

**Goal:** a human confirms that the alarm was seen.

Replace the comment `// PLACE C: the button` with:

```cpp
  loop.add(bench.button->fd(), EPOLLIN, [&](std::uint32_t) {
    while (const auto event = bench.button->read_event()) {
      if (event->pressed) bench.red->set(false);
    }
  });
```

**Run it** on the breadboard. Freeze a node, wait for red, press the button. Expected on the Pi: red goes out as soon as you press.

**Why.** Five kinds of descriptor now share one thread: signals, listener, connections, timer and button. The new one took five lines, and no other line had to change.

## Step 6: Attack it

**Goal:** see each kind of failure once, and know which one you are looking at.

Do the following with a desk and a node on the Pi. Write down the LEDs before you look at the table.

| Attack | What the desk does |
|---|---|
| Ctrl-C in the node's window | "is gone" at once, no red |
| Ctrl-Z in the node's window | yellow after about 3 s, red after about 6 s |
| `echo hello \| nc 127.0.0.1 5140` | nothing at first: 6 bytes are not even a header. Press Ctrl-C in `nc` and it is gone. Wait, and it turns red |
| `echo garbagegarbage \| nc 127.0.0.1 5140` | "talks nonsense: SNP: bad magic", hangs up |
| `nc 127.0.0.1 5140`, and type nothing | yellow, then red |

The last one is the case that module 13 could not handle.

For the real thing you need a second Linux machine that has built the course code. Start the desk with `./pulse_desk 5140 0.0.0.0`, run `still_there` on the other machine with the Pi's address, and pull that machine's network cable. No goodbye arrives, and `ss -tn` on the Pi still says `ESTAB`. After about six seconds your red LED knows better.

> **Safety:** `0.0.0.0` opens the desk to your whole network, without a password. Do that at home only, and stop it afterwards.

> **Pi 4B limit:** All this costs almost nothing. One timer serves every node, however many there are. A thread for each node that sleeps and checks would cost memory and switches for each of them, as you measured in module 12.

## What you built

A server that notices when *nothing* happens, reports it in three colours, and leaves without a mess. The finished version is `m14-timers-signals/tutorial/pulse_desk.cpp`.

Its nodes have a weakness. `still_there` gives up once and ends. Somebody has to walk over and start it again. In the lab you write the four headers that turn it into a device that comes back by itself.
