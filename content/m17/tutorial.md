# Tutorial: mqtt_tap, a window on the wire

You are going to build `mqtt_tap`. It sits between an MQTT client and the broker, passes every byte on, and shows you what went by. The LEDs light up with the traffic, and the button plays the role of a cut cable. In the lab, this tool answers the question "what did my client really send?".

You need the breadboard, mosquitto with the configuration from lesson 5, three SSH windows and about 45 minutes. The program needs no `sudo`, because `pi` is in the group `gpio`. You need `sudo` once, in step 3, to stop the broker.

**No breadboard at hand?** Put `NK_SIM=1` in front of `./mqtt_tap`. LED changes then appear as text, and the Enter key presses the button. The outputs below were recorded that way, without the LED lines.

```text
 mosquitto_pub         mqtt_tap             mosquitto
 +-----------+ :1884 +-----------+ :1883 +------------+
 |  client   |------>| yellow -> |------>|   broker   |
 |           |<------| <- green  |<------|            |
 +-----------+       +-----------+       +------------+
                       button: cut
```

Programs like this are called a proxy. It works because the tools take a port number with `-p`. The client believes that the tap is the broker, and the broker believes that the tap is a client.

## Step 1: Pass everything on

**Goal:** a program that connects two sockets and changes nothing.

Create `~/bench/mqtt_tap.cpp`. The includes cover all steps:

```cpp
#include <sys/epoll.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <iostream>
#include <span>
#include <string>
#include <utility>

#include "nk/bench.hpp"
#include "nk/bytes.hpp"
#include "nk/event_loop.hpp"
#include "nk/signals.hpp"
#include "nk/tcp.hpp"
#include "nk/tcp_server.hpp"
#include "nk/timer.hpp"

using namespace std::chrono_literals;

class Tap {
 public:
  Tap(nk::EventLoop& loop, std::uint16_t listen_port, std::uint16_t broker_port)
      : loop_(loop), broker_port_(broker_port), listener_(nk::tcp_listen(listen_port)) {
    loop_.add(listener_.get(), EPOLLIN, [this](std::uint32_t) { welcome(); });
    std::cout << "tap: port " << nk::local_port(listener_.get()) << " -> broker port " << broker_port_
              << std::endl;
  }

  void hang_up(const std::string& reason) {
    if (!client_) return;
    std::cout << "--- " << reason << " ---" << std::endl;
    loop_.remove(client_.get());   // first out of the loop, then closed
    loop_.remove(broker_.get());
    client_.reset();
    broker_.reset();
  }

 private:
  void welcome() {
    nk::UniqueFd client = nk::tcp_accept(listener_.get()).fd;
    if (client_) return;   // one conversation at a time keeps the output readable
    try {
      broker_ = nk::tcp_connect("localhost", broker_port_);
    } catch (const std::exception& problem) {
      std::cout << "no broker: " << problem.what() << std::endl;
      return;              // `client` closes itself here
    }
    client_ = std::move(client);
    // A side that stops reading may hold us up for 5 seconds, but not for ever.
    nk::set_io_timeout(client_.get(), 5s);
    nk::set_io_timeout(broker_.get(), 5s);
    std::cout << "--- a client has connected ---" << std::endl;
    loop_.add(client_.get(), EPOLLIN, [this](std::uint32_t) {
      pass_on(client_, broker_, "client -> broker");
    });
    loop_.add(broker_.get(), EPOLLIN, [this](std::uint32_t) {
      pass_on(broker_, client_, "broker -> client");
    });
  }

  void pass_on(const nk::UniqueFd& from, const nk::UniqueFd& to, const std::string& direction) {
    try {
      std::array<std::uint8_t, 4096> buffer;
      const std::size_t count = nk::recv_some(from.get(), buffer);
      if (count == 0) return hang_up(direction.substr(0, 6) + " closed the connection");
      const nk::ByteView piece = std::span(buffer).first(count);
      nk::send_all(to.get(), piece);
      std::cout << direction << "  " << piece.size() << " bytes" << std::endl;
    } catch (const std::exception& problem) {
      hang_up(problem.what());
    }
  }

  nk::EventLoop& loop_;
  std::uint16_t broker_port_;
  nk::UniqueFd listener_, client_, broker_;
};

int main(int argc, char** argv) {
  try {
    const auto port = [&](int index, int fallback) {
      return static_cast<std::uint16_t>(argc > index ? std::stoi(argv[index]) : fallback);
    };
    nk::SignalFd signals({SIGINT, SIGTERM});
    nk::EventLoop loop;
    Tap tap(loop, port(1, 1884), port(2, 1883));
    loop.add(signals.fd(), EPOLLIN, [&](std::uint32_t) {
      if (signals.read_signal()) loop.stop();
    });
    loop.run();
    tap.hang_up("tap stopped");
  } catch (const std::exception& problem) {
    std::cerr << "mqtt_tap: " << problem.what() << "\n";
    return 1;
  }
}
```

**Run it:**

```text
pi@sentinel:~/bench $ g++ -std=c++20 -Wall -Wextra -g \
    -I ~/course/code/netkit/include mqtt_tap.cpp -o mqtt_tap
pi@sentinel:~/bench $ ./mqtt_tap
```

In a second window (the login comes from the file you made in lesson 5):

```text
pi@sentinel:~ $ mosquitto_pub -p 1884 -t sentinel/lamp/status -m on -q 1
```

**What you should see:**

```text
tap: port 1884 -> broker port 1883
--- a client has connected ---
client -> broker  31 bytes
broker -> client  4 bytes
client -> broker  28 bytes
broker -> client  4 bytes
client -> broker  2 bytes
--- client closed the connection ---
```

**Why.** The event loop from module 13 waits for both sides at once, so neither has to wait for the other. The sockets themselves stay blocking. That is fine for a tool on your desk with one client at a time. For many clients you would take `Connection`, with its output buffer. The last line may also say `broker closed`: both sides hang up, and it is a race who gets there first.

## Step 2: Give the packets names

**Goal:** see the type of each packet, and its bytes.

Put this above the class:

```cpp
// The upper four bits of the first byte of a packet.
std::string packet_name(std::uint8_t first_byte) {
  switch (first_byte >> 4) {
    case 1: return "CONNECT";
    case 2: return "CONNACK";
    case 3: return "PUBLISH";
    case 4: return "PUBACK";
    case 8: return "SUBSCRIBE";
    case 9: return "SUBACK";
    case 12: return "PINGREQ";
    case 13: return "PINGRESP";
    case 14: return "DISCONNECT";
    default: return "type " + std::to_string(first_byte >> 4);
  }
}
```

Add this below `pass_on`:

```cpp
  // Names the packet at the start of the piece. A piece is whatever recv() returned: it can hold
  // several packets, or the middle of a long one. Cutting them properly is your job in the lab.
  static void show(const std::string& direction, nk::ByteView piece) {
    std::cout << direction << "  " << packet_name(piece[0]) << ", " << piece.size() << " bytes\n"
              << nk::hexdump(piece.first(std::min<std::size_t>(piece.size(), 64))) << std::flush;
  }
```

In `pass_on`, replace the `std::cout` line with `show(direction, piece);`.

**Run it** with the same `mosquitto_pub` command. The beginning:

```text
client -> broker  CONNECT, 31 bytes
0000  10 1d 00 04 4d 51 54 54  04 c2 00 3c 00 00 00 03  |....MQTT...<....|
0010  68 75 62 00 0a 68 75 62  2d 73 65 63 72 65 74     |hub..hub-secret|
broker -> client  CONNACK, 4 bytes
0000  20 02 00 00                                       | ...|
client -> broker  PUBLISH, 28 bytes
0000  32 1a 00 14 73 65 6e 74  69 6e 65 6c 2f 6c 61 6d  |2...sentinel/lam|
0010  70 2f 73 74 61 74 75 73  00 01 6f 6e              |p/status..on|
broker -> client  PUBACK, 4 bytes
0000  40 02 00 01                                       |@...|
```

**Why.** Look at the end of the first dump. There is your password, readable by anyone on the wire. This is what port 1883 means, and why it is open to this Pi only.

Now decode the PUBLISH on paper, with the table from lesson 2: `32` is type 3 with QoS 1. `1a` is 26 bytes. `00 14` announces a topic of 20 bytes. After it comes the packet id, `00 01`. What remains is `6f 6e`, the payload. The PUBACK repeats the id. Decode the CONNECT, too. Which flags are set, and where is the client id?

(The client id is empty: `00 00`. With a clean session this is allowed, and the broker makes one up.)

## Step 3: Traffic lights

**Goal:** yellow lights up for client → broker, green for broker → client, red if there is no broker.

The class gets a `Bench` and a timer. Change the constructor:

```cpp
  Tap(nk::EventLoop& loop, nk::Bench& bench, std::uint16_t listen_port, std::uint16_t broker_port)
      : loop_(loop), bench_(bench), broker_port_(broker_port),
        listener_(nk::tcp_listen(listen_port)) {
    loop_.add(listener_.get(), EPOLLIN, [this](std::uint32_t) { welcome(); });
    loop_.add(lights_out_.fd(), EPOLLIN, [this](std::uint32_t) {
      lights_out_.acknowledge();
      bench_.yellow->set(false);
      bench_.green->set(false);
    });
    std::cout << "tap: port " << nk::local_port(listener_.get()) << " -> broker port " << broker_port_
              << std::endl;
  }
```

Add the two members, `nk::Bench& bench_;` below `loop_` and `nk::TimerFd lights_out_;` at the end. In `welcome`, switch red off after the successful `tcp_connect` and on in the `catch` block:

```cpp
      broker_ = nk::tcp_connect("localhost", broker_port_);
      bench_.red->set(false);
    } catch (const std::exception& problem) {
      std::cout << "no broker: " << problem.what() << std::endl;
      bench_.red->set(true);
```

`pass_on` gets a fourth parameter, `nk::OutputPin& led`. Pass `*bench_.yellow` in the first lambda and `*bench_.green` in the second. After `show(direction, piece);` add:

```cpp
      led.set(true);
      lights_out_.arm(150ms);
```

In `main`, open the bench before the loop, hand it to the tap, and switch the LEDs off at the end:

```cpp
    nk::Bench bench = nk::open_bench();
    nk::EventLoop loop;
    Tap tap(loop, bench, port(1, 1884), port(2, 1883));
```

```cpp
    tap.hang_up("tap stopped");
    for (nk::OutputPin* led : {bench.red.get(), bench.yellow.get(), bench.green.get()}) led->set(false);
```

**Run it** and publish again. Expected on the Pi: yellow and green flash together for a moment. Then stop the broker with `sudo systemctl stop mosquitto` and publish once more. Red stays on. Start the broker again, publish, and red goes off.

**Why.** A packet passes in less than a millisecond, far too fast for your eyes. So the LED stays on for 150 ms after the last packet. Arming a running timer replaces its old time, so a burst of packets gives one long light.

> **Pi 4B limit:** The breadboard has only three LEDs, so each colour carries one message at a time. That is why we show the direction, and not the type of the packet. Nine types would need a display.

## Step 4: Cut the cable

**Goal:** the button ends both connections without a DISCONNECT.

In the constructor, before the `std::cout` line, add:

```cpp
    loop_.add(bench_.button->fd(), EPOLLIN, [this](std::uint32_t) {
      while (const auto event = bench_.button->read_event()) {
        if (event->pressed) hang_up("cable pulled");
      }
    });
    if (bench_.simulated && ::isatty(STDIN_FILENO)) {
      loop_.add(STDIN_FILENO, EPOLLIN, [this](std::uint32_t) {
        std::array<char, 100> ignored;
        if (::read(STDIN_FILENO, ignored.data(), ignored.size()) > 0) hang_up("cable pulled");
        else loop_.remove(STDIN_FILENO);
      });
    }
```

The second half is only for the simulation. `isatty` asks whether standard input is a keyboard.

**Run it** with three windows. The first runs the tap. The second watches the broker directly, past the tap:

```text
pi@sentinel:~ $ mosquitto_sub -t sentinel/lamp/status -v
```

The third is a "lamp" with a last will. It goes through the tap:

```text
pi@sentinel:~ $ mosquitto_sub -p 1884 -i lamp -k 5 \
    -t sentinel/lamp/command \
    --will-topic sentinel/lamp/status --will-payload offline
```

Wait for a ping, then press the button. The second window prints:

```text
sentinel/lamp/status offline
```

And the tap shows (the hex dumps are left out here):

```text
client -> broker  SUBSCRIBE, 28 bytes
broker -> client  SUBACK, 5 bytes
client -> broker  PINGREQ, 2 bytes
broker -> client  PINGRESP, 2 bytes
--- cable pulled ---
--- a client has connected ---
client -> broker  CONNECT, 66 bytes
```

**Why.** The broker saw a connection end without a goodbye, so it published the will. A second later the lamp is back: `mosquitto_sub` reconnects by itself. Now stop the lamp with Ctrl-C. The tap shows a DISCONNECT, and this time no `offline` appears. You have seen both ways to leave.

## Step 5: Find the lie

**Goal:** discover where the tap's output is wrong.

Publish with QoS 0 a few times and look closely at the PUBLISH:

```text
pi@sentinel:~ $ mosquitto_pub -p 1884 -t sentinel/a/status -m hello
```

```text
client -> broker  PUBLISH, 28 bytes
0000  30 18 00 11 73 65 6e 74  69 6e 65 6c 2f 61 2f 73  |0...sentinel/a/s|
0010  74 61 74 75 73 68 65 6c  6c 6f e0 00              |tatushello..|
```

The length says `18`, which is 24. With the two header bytes, the packet ends after 26 bytes. The last two, `e0 00`, are a DISCONNECT that travelled in the same piece. Our tap calls the whole piece "PUBLISH" and never mentions the goodbye.

**Why.** With QoS 0 the client has nothing to wait for, so both packets are sent at almost the same time. TCP is a byte stream (module 07). A tool for your eyes may live with that. A client may not: it would take `e0 00` for part of the payload, or lose the packet behind it. What is missing is a decoder that reads the length and cuts exactly there. You know its shape from module 09, and you know the length format from lesson 2.

## What you built

A proxy with an event loop, two sockets, three LEDs and a button. The finished version is in `m17-mqtt/tutorial/mqtt_tap.cpp`. Keep it: when your own client does something odd in the lab, let it connect to port 1884 and read what it says.
