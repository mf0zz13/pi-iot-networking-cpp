# Tutorial: echo_light, a lamp that says "somebody knocked"

You are going to build `echo_light`. Each time somebody pings your Pi, the yellow LED on the breadboard blinks. Press the button, and the program reports what it has seen.

The kernel answers pings by itself and tells no program about it. So a normal socket cannot help. Only a tap on the interface sees the knock.

You need the circuit from module 03 (yellow LED on GPIO27, button on GPIO23), a laptop that can ping the Pi, two SSH windows and about 35 minutes. Instead of `eth0`, write `wlan0` if your Pi uses Wi-Fi.

**Without the breadboard:** put `NK_SIM=1` in front of the program. The LED then becomes lines of text, as in the outputs below. The button works on real hardware only.

> **Safety:** `echo_light` looks at the traffic of your own Pi. Run it there and in your own network, nowhere else.

## Step 1: Look before you build

**Goal:** know what a knock looks like. In the first window:

```text
$ sudo tcpdump -n -e -t -i eth0 icmp
```

From the laptop, `ping sentinel.local`. (If the laptop uses IPv6, you see nothing. Ping the Pi's IPv4 address instead; `ip -br addr` shows it.)

**What you should see.** From the practice network, long lines broken here:

```text
a4:c3:f0:5d:88:21 > dc:a6:32:4b:07:1e, ethertype IPv4 (0x0800),
    length 98: 192.168.1.23 > 192.168.1.50:
    ICMP echo request, id 22391, seq 2, length 64
dc:a6:32:4b:07:1e > a4:c3:f0:5d:88:21, ethertype IPv4 (0x0800),
    length 98: 192.168.1.50 > 192.168.1.23:
    ICMP echo reply, id 22391, seq 2, length 64
```

**Why.** Two facts shape the program. Each ping makes two frames, and only the first is a knock. And 98 bytes are 14 + 20 + 64: Ethernet, IPv4, ICMP. You know every one of these headers now.

## Step 2: Open a tap, with one permission

**Goal:** a program that receives frames, without running as root.

```text
pi@sentinel:~ $ mkdir -p ~/bench && cd ~/bench
pi@sentinel:~/bench $ nano echo_light.cpp
```

```cpp
// Blinks the yellow LED each time somebody pings this Pi. The button prints a report.
// Needs CAP_NET_RAW: sudo setcap cap_net_raw+ep ./echo_light
// For your own Pi, on your own network.
#include <arpa/inet.h>
#include <linux/if_ether.h>
#include <linux/if_packet.h>
#include <net/if.h>
#include <sys/socket.h>

#include <iostream>
#include <string>

#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

nk::UniqueFd open_tap(const std::string& interface) {
  const unsigned index = ::if_nametoindex(interface.c_str());
  if (index == 0) nk::throw_errno("interface '" + interface + "'");
  nk::UniqueFd fd(::socket(AF_PACKET, SOCK_RAW | SOCK_CLOEXEC, 0));
  if (!fd) nk::throw_errno("packet socket (is the capability set?)");
  sockaddr_ll where{};
  where.sll_family = AF_PACKET;
  where.sll_protocol = htons(ETH_P_IP);   // IPv4 only, and only what comes in (lesson 1)
  where.sll_ifindex = static_cast<int>(index);
  if (::bind(fd.get(), reinterpret_cast<const sockaddr*>(&where), sizeof where) < 0) {
    nk::throw_errno("bind to " + interface);
  }
  return fd;
}

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: echo_light INTERFACE\n";
    return 2;
  }
  try {
    const nk::UniqueFd tap = open_tap(argv[1]);
    nk::Bytes buffer(65536);
    for (int i = 0; i < 4; ++i) {
      const ssize_t size = ::recv(tap.get(), buffer.data(), buffer.size(), 0);
      if (size < 0) nk::throw_errno("receive frame");
      std::cout << size << " bytes" << std::endl;
    }
  } catch (const std::exception& problem) {
    std::cerr << "echo_light: " << problem.what() << "\n";
    return 1;
  }
}
```

**Run it:**

```text
$ g++ -std=c++20 -Wall -Wextra -Wpedantic -I ~/course/code/netkit/include \
    echo_light.cpp -o echo_light
$ ./echo_light eth0
echo_light: packet socket (is the capability set?): Operation not permitted
$ sudo setcap cap_net_raw+ep ./echo_light
$ ./echo_light eth0
```

Now ping from the laptop. **What you should see:** four sizes, then the program ends. In the practice network, two normal pings and two with 100 data bytes (`ping -s 100`):

```text
98 bytes
98 bytes
142 bytes
142 bytes
```

Over SSH, smaller frames of your own session are mixed in.

**Why.** `open_tap` is the function from lesson 1 with one change: `ETH_P_IP` in place of `ETH_P_ALL`. It has two effects.

| | `ETH_P_ALL` | `ETH_P_IP` |
|---|---|---|
| Kinds | everything | IPv4 only |
| Directions | in and out | **only what comes in** |

That is why the replies are missing, although step 1 showed them. Lesson 1 has the reason. A tap for one type stands in the list that the kernel searches for a frame that has **arrived**. For a frame that leaves, it serves only the taps for `ETH_P_ALL`, and tcpdump is one of those.

Don't take it on trust. Write `ETH_P_ALL` for a moment, compile, `setcap`, and ping **once**: now one ping prints two sizes, the request and your Pi's reply. Then change it back.

For a door light, "only what comes in" is exactly right. The kernel throws away what we don't want before it wakes our program, and on a small board each wakeup saved is worth something.

The error text contains a question, "is the capability set?". You will compile this program several times today, and each new file has lost its permission. Your future self will be glad of the hint.

## Step 3: Recognise a knock

**Goal:** a function that says "this is an echo request from …", or "it is not".

Add `<cstdint>`, `<optional>` and `"nk/ipv4.hpp"` to the includes. Put this above `main`:

```cpp
struct Knock {
  nk::Ipv4Addr from;
  std::uint16_t seq;
};

// An echo request, or nullopt for any other healthy packet. ParseError if the frame is damaged.
std::optional<Knock> find_knock(nk::ByteView frame) {
  nk::ByteReader in(frame);
  in.bytes(14);   // Ethernet header: the kernel has already checked that this is IPv4 for us
  const std::size_t header_length = (in.u8() & 0x0F) * std::size_t{4};
  if (header_length < 20) throw nk::ParseError("IPv4 header too short");
  in.bytes(5);    // priority, total length, id
  const std::uint16_t fragment = in.u16();
  in.u8();        // ttl
  if (in.u8() != 1) return std::nullopt;               // not ICMP
  if ((fragment & 0x1FFF) != 0) return std::nullopt;   // a later piece: no ICMP header inside
  in.u16();       // checksum
  const nk::Ipv4Addr from{in.u32()};
  in.u32();       // destination
  in.bytes(header_length - 20);   // options

  if (in.u8() != 8) return std::nullopt;   // not an echo request
  in.bytes(5);    // code, checksum, id
  return Knock{from, in.u16()};
}
```

And replace the line in `main` that prints the size:

```cpp
      const auto knock = find_knock(nk::ByteView(buffer).first(static_cast<std::size_t>(size)));
      if (knock) {
        std::cout << "ping from " << knock->from.to_string() << ", seq " << knock->seq << std::endl;
      } else {
        std::cout << "something else, " << size << " bytes" << std::endl;
      }
```

**Run it:** compile, `setcap`, start. In the practice network, two pings, one UDP datagram and another ping gave:

```text
ping from 192.168.1.23, seq 1
ping from 192.168.1.23, seq 2
something else, 44 bytes
ping from 192.168.1.23, seq 1
```

**Why.** The function has three possible ends, and they mean different things:

| Result | Meaning |
|---|---|
| a `Knock` | an echo request |
| `nullopt` | a healthy packet, but not for us |
| `ParseError` | a damaged packet |

Most traffic is "not for us", so that is not an error. The order of the questions follows the packet: is it ICMP, does it contain an ICMP header at all, is it type 8?

The check of the offset matters for big pings. `ping -s 3000` arrives in three pieces. Only the first one has the ICMP header. Without the check, we would read a data byte of the later pieces as the type, and sometimes it would be an 8.

This parser reads only what the lamp needs. It does not check the total length, because it never uses the end of the packet. In the lab you write the complete one.

## Step 4: Into the event loop

**Goal:** run until Ctrl-C, survive damaged packets, and count.

The program will soon wait for four things: frames, a timer, a button and Ctrl-C. That calls for the loop from module 13 and the `SignalFd` from module 14.

The handler will also ask for whom a frame was meant. `recvfrom` can tell: next to the frame it fills in a `sockaddr_ll`, the struct from lesson 1. Its field `sll_pkttype` is `PACKET_HOST` if the frame was addressed to this machine alone.

Add these includes:

```cpp
#include <sys/epoll.h>

#include <cerrno>
#include <csignal>

#include "nk/event_loop.hpp"
#include "nk/signals.hpp"
```

Replace the content of the `try` block:

```cpp
    nk::SignalFd signals({SIGINT, SIGTERM});
    const nk::UniqueFd tap = open_tap(argv[1]);
    nk::EventLoop loop;
    nk::Bytes buffer(65536);
    unsigned long frames = 0, knocks = 0, damaged = 0;

    auto report = [&] {
      std::cout << frames << " packets in, " << knocks << " pings, " << damaged << " damaged" << std::endl;
    };

    loop.add(tap.get(), EPOLLIN, [&](std::uint32_t) {
      sockaddr_ll sender{};
      socklen_t length = sizeof sender;
      const ssize_t size = ::recvfrom(tap.get(), buffer.data(), buffer.size(), MSG_DONTWAIT,
                                      reinterpret_cast<sockaddr*>(&sender), &length);
      if (size < 0) {
        if (errno == EAGAIN || errno == EINTR) return;
        nk::throw_errno("receive frame");
      }
      ++frames;
      if (sender.sll_pkttype != PACKET_HOST) return;   // broadcast or multicast: not for us alone
      try {
        const auto knock = find_knock(nk::ByteView(buffer).first(static_cast<std::size_t>(size)));
        if (!knock) return;
        ++knocks;
        std::cout << "ping from " << knock->from.to_string() << ", seq " << knock->seq << std::endl;
      } catch (const nk::ParseError&) {
        ++damaged;   // a stranger's mistake must never stop our program
      }
    });

    loop.add(signals.fd(), EPOLLIN, [&](std::uint32_t) {
      signals.read_signal();
      loop.stop();
    });

    std::cout << "waiting for pings on " << argv[1] << std::endl;
    loop.run();
    report();
```

**Run it:** compile, `setcap`, start, ping three times, Ctrl-C:

```text
$ ./echo_light eth0
waiting for pings on eth0
ping from 192.168.1.23, seq 1
ping from 192.168.1.23, seq 2
ping from 192.168.1.23, seq 3
3 packets in, 3 pings, 0 damaged
```

On your Pi the first number is much larger: your SSH session sends packets too.

**Why.**

- We leave out everything that is not `PACKET_HOST`: frames to everybody and to groups. A ping to the broadcast address of the network is addressed to everybody. Linux does not answer it by default, so our lamp stays dark as well.
- One `recvfrom` per turn is enough. The loop is level-triggered. If more frames are waiting, it calls us again.
- `catch` sits **inside** the handler, around one packet. A damaged packet is counted, and the loop goes on. If the exception left the handler, any stranger could end our program with a single bad packet.
- We print only for pings. A line per packet would feed on itself over SSH: our line leaves, and the laptop's acknowledgement comes in as the next packet.

> **Common mistake:** Trusting the address in "ping from". The sender writes it, and nobody checks it. For a lamp that is fine. Never open a door because of it.

## Step 5: Light the lamp

**Goal:** a blink for each ping, and a report at the press of the button.

First, three more includes: `<chrono>`, `"nk/bench.hpp"` and `"nk/timer.hpp"`.

Then this line, at the very top of the `try` block:

```cpp
    using namespace std::chrono_literals;
```

And two new objects, directly **after** the line `const nk::UniqueFd tap = open_tap(argv[1]);`:

```cpp
    nk::Bench bench = nk::open_bench();
    nk::TimerFd light_off;
```

In the frame handler, directly after the line that prints "ping from":

```cpp
        if (!bench.yellow->get()) {   // a light that is already on keeps its old end time
          bench.yellow->set(true);
          light_off.arm(60ms);
        }
```

Two new handlers, in front of the one for the signals:

```cpp
    loop.add(light_off.fd(), EPOLLIN, [&](std::uint32_t) {
      light_off.acknowledge();
      bench.yellow->set(false);
    });

    loop.add(bench.button->fd(), EPOLLIN, [&](std::uint32_t) {
      while (const auto event = bench.button->read_event()) {
        if (event->pressed) report();
      }
    });
```

And after `loop.run();`, switch the lamp off: `bench.yellow->set(false);`

**Run it.** In the simulation, with one ping:

```text
$ NK_SIM=1 ./echo_light eth0
waiting for pings on eth0
ping from 192.168.1.23, seq 1
[yellow] ON
[yellow] off
```

Then on the real circuit: `./echo_light eth0`. Your user is in the `gpio` group, and the program has its one capability. Root is not involved. **Expected on the Pi:** the yellow LED blinks once per second while the laptop pings. Press the button for a line such as `212 packets in, 31 pings, 0 damaged`.

**Why.** The handler switches the LED on and sets a timer for 60 ms. It does not sleep. During a sleep, the loop would stand still, and the frames would pile up.

Look at the `if`. A ping that arrives while the lamp is on does not extend the time. If it did, ten pings per second would still blink, but twenty would keep the lamp on without a break, and it would look like a fault. We tried it with 100 pings in less than two seconds. The lamp blinked 26 times: too fast to count, but visibly alive.

> **Pi 4B limit:** Yellow means "busy" in our colour scheme from module 03, and all three LEDs together stay far below the current that the pins may deliver. We use one LED for a short time. A blink of 60 ms is short for a computer and long enough for an eye.

## Step 6: Three experiments

**Goal:** predict first, then try.

| Experiment | Your prediction? | What happens |
|---|---|---|
| On the Pi: ping the Pi's own address | | no blink on `eth0` |
| On the laptop: `ping -s 3000` | | one blink per ping |
| On the Pi: ping the laptop | | no blink |

**Why.** A packet to your own address never leaves the machine. It goes through `lo`, even if you use the address of `eth0`. Start `./echo_light lo` and try again: now it blinks. In the second case three pieces arrive, and only the first counts. In the third case your Pi sends the requests, and what comes in are replies, type 0.

What does a damaged packet do? We sent two broken ones in the practice network, one with a header length of 4 and one cut off after 30 bytes:

```text
waiting for pings on eth0
2 packets in, 0 pings, 2 damaged
```

The program counted them and stayed alive.

When you are finished, take the permission away again, or delete the file. Whoever can start this program can use its capability:

```text
$ sudo setcap -r ./echo_light
```

## What you built

A detector on the lowest level that software can reach, with one permission, one thread and one lamp. The finished program is in `~/course/code/m18-packets/tutorial/echo_light.cpp`.

You parsed one kind of packet, and you skipped most of the fields. In the lab you write a parser for all of them, and it will name every frame on your network.
