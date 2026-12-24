# Tutorial: doorbell, a bell without a cable

You are going to build a doorbell. Press the button on your breadboard, and every machine in the local network that runs the listener reports it, without anybody typing an address. Then you put the bell behind a bad network, watch rings disappear, and repair that.

You need the circuit from module 03 (button on GPIO23, yellow LED on GPIO27, red LED on GPIO17), two or three SSH sessions to the Pi and about 35 minutes. No `sudo`. The finished program is `m10-udp-discovery/tutorial/doorbell.cpp`. Build the module once, because you will need the relay from lesson 3:

```text
pi@sentinel:~/course/code $ cmake -S m10-udp-discovery -B build/m10
pi@sentinel:~/course/code $ cmake --build build/m10 -j2
pi@sentinel:~/course/code $ mkdir -p ~/bench && cd ~/bench
pi@sentinel:~/bench $ nano doorbell.cpp
```

**Without the breadboard:** put `NK_SIM=1` in front of the command. Nobody can press a simulated button, so the bell can also ring by itself, a given number of times.

## Step 1: The message

**Goal:** twelve bytes that say "ring number 7 of this bell".

```text
 | "BELL"  | session | ring number |
 | 4 bytes | u32     | u32, from 1 |
```

The first four bytes are the magic number. The session is a random number, chosen when the bell starts. You will see in step 6 what it is for. Start the file with this:

```cpp
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>

#include <chrono>
#include <cstdint>
#include <iostream>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>

#include "nk/address.hpp"
#include "nk/bench.hpp"
#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/ipv4.hpp"
#include "nk/unique_fd.hpp"

const std::string group = "239.255.42.42";
constexpr std::uint16_t bell_port = 7040;

// ---- step 1: the message -----------------------------------------------------------

struct Ring {
  std::uint32_t session;   // chosen anew at every start of the bell
  std::uint32_t number;
};

nk::Bytes encode_ring(const Ring& ring) {
  return nk::ByteWriter().text("BELL").u32(ring.session).u32(ring.number).take();
}

Ring parse_ring(nk::ByteView datagram) {
  nk::ByteReader reader(datagram);
  if (nk::to_text(reader.bytes(4)) != "BELL") throw nk::ParseError("not a bell");
  const std::uint32_t session = reader.u32();
  const std::uint32_t number = reader.u32();
  if (reader.remaining() != 0) throw nk::ParseError("too long");
  return {session, number};
}
```

And a first `main`, which we will replace:

```cpp
int main() {
  std::cout << nk::hexdump(encode_ring({0xAABBCCDD, 7}));
}
```

**Run it:**

```text
pi@sentinel:~/bench $ g++ -std=c++20 -Wall -Wextra -Wpedantic -I ~/course/code/netkit/include doorbell.cpp -o doorbell
pi@sentinel:~/bench $ ./doorbell
0000  42 45 4c 4c aa bb cc dd  00 00 00 07              |BELL........|
```

**Why.** There is no length field, because the datagram has a length of its own. `parse_ring` uses that: too short makes `ByteReader` throw, and `remaining()` catches what is too long. The type of the message is settled in the first line of the function.

## Step 2: Listen

**Goal:** a receiver that belongs to the group and survives rubbish.

Below `parse_ring`:

```cpp
nk::UniqueFd open_socket() {
  nk::UniqueFd fd(::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0));
  if (!fd) nk::throw_errno("socket");
  return fd;
}

void listen(std::uint16_t port) {
  const nk::UniqueFd fd = open_socket();
  const nk::SocketAddress all = nk::resolve("0.0.0.0", port, SOCK_DGRAM).front();
  if (::bind(fd.get(), all.data(), all.length) < 0) nk::throw_errno("bind " + all.to_string());
  ip_mreq membership{};   // imr_interface stays 0.0.0.0: the kernel chooses
  membership.imr_multiaddr.s_addr = htonl(nk::Ipv4Addr::parse(group).value().value);
  if (::setsockopt(fd.get(), IPPROTO_IP, IP_ADD_MEMBERSHIP, &membership, sizeof membership) < 0) {
    nk::throw_errno("join " + group);
  }
  std::cout << "listening on port " << port << std::endl;

  while (true) {
    std::uint8_t buffer[64];
    const ssize_t n = ::recvfrom(fd.get(), buffer, sizeof buffer, 0, nullptr, nullptr);
    if (n < 0) nk::throw_errno("recvfrom");
    try {
      const Ring ring = parse_ring(nk::ByteView(buffer, static_cast<std::size_t>(n)));
      std::cout << "ring " << ring.number << std::endl;
    } catch (const nk::ParseError& problem) {
      std::cout << "ignored a datagram: " << problem.what() << std::endl;
    }
  }
}
```

Replace `main`:

```cpp
int main() {
  try {
    listen(bell_port);
  } catch (const std::exception& problem) {
    std::cerr << "doorbell: " << problem.what() << "\n";
    return 1;
  }
}
```

**Run it.** Start `./doorbell` in one session. In a second one, be the bell by hand. `nc` needs no group: the socket is bound to `0.0.0.0`, so it takes datagrams for any address of the Pi.

```text
$ printf 'BELL\0\0\0\1\0\0\0\7' | nc -u -q0 127.0.0.1 7040
$ printf 'BELL\0' | nc -u -q0 127.0.0.1 7040
$ printf 'hello' | nc -u -q0 127.0.0.1 7040
```

**What you should see** in the first session:

```text
listening on port 7040
ring 7
ignored a datagram: message ends too early
ignored a datagram: not a bell
```

**Why.** This is lesson 5: bind to `0.0.0.0`, then join. The inner `try` sits inside the loop. One bad datagram gets one line of text, and the listener goes on. In module 09 a `ParseError` ended the connection. Here there is none to end.

The port 7040 is an agreement between bell and listener, like the 7009 of SNP. It appears in no message.

## Step 3: Ring

**Goal:** the same program can also send.

Below `listen`:

```cpp
void send_ring(int fd, const nk::SocketAddress& to, const Ring& ring) {
  const nk::Bytes data = encode_ring(ring);
  if (::sendto(fd, data.data(), data.size(), 0, to.data(), to.length) < 0) {
    nk::throw_errno("send to " + to.to_string());
  }
}

void ring(const nk::SocketAddress& to, std::uint32_t times) {
  const nk::UniqueFd fd = open_socket();
  Ring next{std::random_device{}(), 0};
  while (next.number < times) {
    ++next.number;
    send_ring(fd.get(), to, next);
    std::cout << "sent ring " << next.number << std::endl;
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
  }
}
```

And the final `main`:

```cpp
int main(int argc, char** argv) {
  const std::string mode = argc > 1 ? argv[1] : "";
  try {
    if (mode == "ring" && (argc == 2 || argc == 4 || argc == 5)) {
      const std::string address = argc > 3 ? argv[2] : group;
      const auto port = static_cast<std::uint16_t>(argc > 3 ? std::stoi(argv[3]) : bell_port);
      ring(nk::resolve(address, port, SOCK_DGRAM).front(),
           argc > 4 ? static_cast<std::uint32_t>(std::stoul(argv[4])) : 0);
    } else if (mode == "listen" && argc <= 3) {
      listen(static_cast<std::uint16_t>(argc > 2 ? std::stoi(argv[2]) : bell_port));
    } else {
      std::cerr << "usage: doorbell ring [ADDRESS PORT [TIMES]] | listen [PORT]\n";
      return 2;
    }
  } catch (const std::exception& problem) {
    std::cerr << "doorbell: " << problem.what() << "\n";
    return 1;
  }
}
```

**Run it.** `./doorbell listen` in the first session, and in the second:

```text
pi@sentinel:~/bench $ ./doorbell ring 239.255.42.42 7040 3
sent ring 1
sent ring 2
sent ring 3
```

**What you should see** in the first session:

```text
listening on port 7040
ring 1
ring 2
ring 3
```

If you have a second Linux machine, start a listener there. It reports the rings as well, and you did not tell the bell about it.

**Why.** The bell does not join the group. A sender does not have to. The number of rings goes into `main` as `TIMES`; without it, `times` is 0 and the loop ends at once. That case belongs to the button.

Read the usage line with its brackets: `ring [ADDRESS PORT [TIMES]]`. Address and port come together or not at all. So `argc` may be 2 (`ring` alone, to the group), 4 (with address and port) or 5 (with `TIMES` too). 3 would be an address without a port, and you get the usage line.

`std::random_device{}()` makes the session number. The braces create the object from lesson 3, and the round brackets ask it for one number.

## Step 4: The button

**Goal:** a press on GPIO23 rings the bell. Yellow means "sending", red means "that did not work".

Put this above `ring`, and replace `ring` by the new version:

```cpp
void wait_for_press(nk::InputPin& button) {
  while (true) {
    pollfd waiter{button.fd(), POLLIN, 0};
    if (::poll(&waiter, 1, -1) < 0) nk::throw_errno("poll");
    const auto event = button.read_event();
    if (event && event->pressed) return;
  }
}

void ring(const nk::SocketAddress& to, std::uint32_t times) {
  nk::Bench bench = nk::open_bench();
  const nk::UniqueFd fd = open_socket();
  Ring next{std::random_device{}(), 0};
  std::cout << (times > 0 ? "ringing by myself" : "press the button to ring") << std::endl;
  while (times == 0 || next.number < times) {
    if (times == 0) wait_for_press(*bench.button);
    ++next.number;
    bench.yellow->set(true);
    try {
      send_ring(fd.get(), to, next);
      bench.red->set(false);
      std::cout << "sent ring " << next.number << std::endl;
    } catch (const std::system_error& problem) {   // no network right now: keep the bell alive
      bench.red->set(true);
      std::cout << "ring " << next.number << " failed: " << problem.what() << std::endl;
    }
    bench.yellow->set(false);
    if (times > 0) std::this_thread::sleep_for(std::chrono::milliseconds(300));
  }
}
```

**Run it:** `./doorbell ring`, without `NK_SIM=1`.

**What you should see.** Expected on the Pi: each press gives a short flash of the yellow LED and one line in the listener. Now unplug the network cable (or, on Wi-Fi, look at the box below), wait ten seconds and press again. The red LED goes on and stays on. In simulation, with the network switched off, it looks like this:

```text
$ NK_SIM=1 ./doorbell ring 239.255.42.42 7040 1
ringing by myself
[yellow] ON
[red] ON
ring 1 failed: send to 239.255.42.42:7040: Network is unreachable
[yellow] off
```

**Why.** `poll` with -1 waits for the button without a limit, as in module 03. A failed send throws, and we catch it inside the loop. A bell that ends because somebody restarted the router would be a bad bell.

> **Pi 4B limit:** If you reach the Pi over the cable that you unplug, your SSH window freezes. The LEDs still tell you what happens. If the Pi has both a cable and Wi-Fi, the kernel changes to the other interface after a moment, and red goes off again at the next press. If Wi-Fi is your only connection, skip this test.

> **Common mistake:** Starting two programs that both open the breadboard. The second one ends with `Device or resource busy`, because a GPIO line belongs to one program at a time. The listener does not touch the pins, so it may run beside the bell.

## Step 5: Put it on a bad line

**Goal:** see what a doorbell is worth when half of the datagrams disappear.

Three sessions: the listener, the relay, and the bell. The bell now rings at the relay's address:

```text
pi@sentinel:~/bench $ ./doorbell listen
```

```text
pi@sentinel:~/course/code $ ./build/m10/lossy_relay 7030 127.0.0.1 7040 50 0 0 5
```

```text
pi@sentinel:~/bench $ ./doorbell ring 127.0.0.1 7030 8
```

**What you should see** in the listener:

```text
listening on port 7040
ring 3
ring 4
ring 6
ring 7
```

Rings 1, 2, 5 and 8 are gone: half of them. The bell itself reported `sent ring 1` to `sent ring 8`, and no error.

**Why.** You know it from lesson 3. The sender cannot know. The listener could: the numbers have gaps.

## Step 6: Say it three times

**Goal:** fewer lost rings, no double ones, and honesty about the rest.

Nobody answers a doorbell, so "ask again if no answer comes" does not work here. The other way is to send every ring three times, always. Replace `send_ring`:

```cpp
void send_ring(int fd, const nk::SocketAddress& to, const Ring& ring) {
  const nk::Bytes data = encode_ring(ring);
  for (int copy = 0; copy < 3; ++copy) {
    if (copy > 0) std::this_thread::sleep_for(std::chrono::milliseconds(60));
    if (::sendto(fd, data.data(), data.size(), 0, to.data(), to.length) < 0) {
      nk::throw_errno("send to " + to.to_string());
    }
  }
}
```

Now the listener would report each ring up to three times. So it has to remember. Put this class above `listen`:

```cpp
class RingLog {
 public:
  void received(const Ring& ring) {
    if (!last_ || last_->session != ring.session) {
      std::cout << "a bell has started" << std::endl;
      last_ = Ring{ring.session, 0};
    }
    if (ring.number <= last_->number) return;   // another copy of a ring we know
    const std::uint32_t missed = ring.number - last_->number - 1;
    if (missed > 0) std::cout << "missed " << missed << std::endl;
    std::cout << "ring " << ring.number << std::endl;
    last_ = ring;
  }

 private:
  std::optional<Ring> last_;
};
```

In `listen`, create the log before the loop, and use it instead of the line that prints the ring:

```cpp
  RingLog log;
```

```cpp
      log.received(parse_ring(nk::ByteView(buffer, static_cast<std::size_t>(n))));
```

**Run it** with the same relay and the same seed. Restart all three programs.

**What you should see** in the listener:

```text
listening on port 7040
a bell has started
ring 1
ring 2
ring 3
ring 4
missed 1
ring 6
missed 1
ring 8
```

**Why.**

- With half of the datagrams lost, all three copies are lost in 0.5 × 0.5 × 0.5 = 12.5 % of the cases. So we expect about one missed ring in eight, instead of four. This run had two, number 5 and number 7: all three copies of each were dropped. Chance does not deal in averages, and eight rings are few.
- The copies are 60 ms apart. Loss often comes in bursts: a full queue, or a disturbance on the Wi-Fi. Three copies within the same millisecond would be lost together.
- `missed` tells the truth about what is left. A bell that hides its losses is worse than one that has some.
- The session deals with a restart. The bell begins again at 1, and without the session the listener would think "I have had 1, 2 and 3 already" and stay silent. The number is random and not the time, since the Pi has no battery for its clock and can start twice with the same time.

Go back to the breadboard and run `./doorbell ring` and `./doorbell listen` once more without the relay. One press, one ring.

## What you have now

- A device that reaches every listener in the local network without knowing one address.
- A one-way message that is sent several times, and a receiver that counts it once.
- The bell says "here I am, something happened". It cannot be asked anything.

In the lab the other direction follows: somebody calls "who is there?", and your Pi answers.
