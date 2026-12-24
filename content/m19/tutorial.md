# Tutorial: softwire, a cable made of C++

You are going to build `softwire`. It is a network cable, and it is a program. Two rooms are connected through it, every packet passes through your code, and your LEDs show what happens. The button on the breadboard pulls the plug.

| LED | Meaning |
|---|---|
| green | plugged in |
| yellow | a packet is passing |
| red | unplugged |

You need the circuit from module 03 (red GPIO17, yellow GPIO27, green GPIO22, button GPIO23), two SSH windows and about 40 minutes. The program needs `sudo`, because it creates interfaces. Your home network is not touched.

**Without the breadboard:** start it with `sudo NK_SIM=1 ./softwire`. Then Enter presses the button. The outputs below come from such a run, so they contain lines like `[green] ON`.

## Step 1: Two ends

**Goal:** a program that creates the two interfaces `tunL` and `tunR`.

```text
pi@sentinel:~ $ mkdir -p ~/bench && cd ~/bench
pi@sentinel:~/bench $ cp ~/course/code/m19-pi-router/demos/rooms.sh .
pi@sentinel:~/bench $ nano softwire.cpp
```

```cpp
#include <fcntl.h>
#include <linux/if_tun.h>
#include <net/if.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <iostream>
#include <string>

#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

nk::UniqueFd open_end(const char* name) {
  nk::UniqueFd fd(::open("/dev/net/tun", O_RDWR | O_CLOEXEC));
  if (!fd) nk::throw_errno("open /dev/net/tun");
  ifreq request{};
  std::strcpy(request.ifr_name, name);   // ours are short: 15 characters is the limit
  request.ifr_flags = IFF_TUN | IFF_NO_PI;
  if (::ioctl(fd.get(), TUNSETIFF, &request) < 0) nk::throw_errno(std::string("create ") + name);
  return fd;
}

int main() {
  try {
    const nk::UniqueFd left = open_end("tunL"), right = open_end("tunR");
    std::cout << "both ends are there; Enter stops me" << std::endl;
    std::cin.get();
  } catch (const std::exception& problem) {
    std::cerr << "softwire: " << problem.what() << "\n";
    return 1;
  }
}
```

**Run it:**

```text
$ g++ -std=c++20 -Wall -Wextra -Wpedantic -g -I ~/course/code/netkit/include \
    softwire.cpp -o softwire
$ sudo ./softwire
both ends are there; Enter stops me
```

In the second window:

```text
$ ip -br link show type tun
tunL             DOWN           <POINTOPOINT,MULTICAST,NOARP>
tunR             DOWN           <POINTOPOINT,MULTICAST,NOARP>
```

**Why.** These are the three steps from lesson 3. Both interfaces are `DOWN`, since nobody has switched them on. Press Enter and look again: they are gone with their descriptors.

## Step 2: Carry packets

**Goal:** what goes in on the left comes out on the right, and the other way round.

Add the include `"nk/event_loop.hpp"` and this function:

```cpp
void carry(int from, int to) {
  nk::Bytes packet(65536);
  const ssize_t got = ::read(from, packet.data(), packet.size());
  if (got < 0) nk::throw_errno("read");
  packet.resize(static_cast<std::size_t>(got));
  // EIO: the other end is not switched on yet. A real cable would lose the packet, too.
  if (::write(to, packet.data(), packet.size()) < 0 && errno != EIO) nk::throw_errno("write");
}
```

In `main`, replace the lines with `std::cout` and `std::cin`:

```cpp
    nk::EventLoop loop;
    loop.add(left.get(), EPOLLIN, [&](std::uint32_t) { carry(left.get(), right.get()); });
    loop.add(right.get(), EPOLLIN, [&](std::uint32_t) { carry(right.get(), left.get()); });
    std::cout << "carrying; Ctrl-C stops me" << std::endl;
    loop.run();
```

**Run it:** compile, start `sudo ./softwire`, and in the second window put the ends into two rooms. The script gives `tunL` the address 10.5.0.1 in `left`, and `tunR` 10.5.0.2 in `right`:

```text
$ sudo bash rooms.sh wire
$ sudo ip netns exec left ping -c 2 10.5.0.2
64 bytes from 10.5.0.2: icmp_seq=1 ttl=64 time=0.122 ms
64 bytes from 10.5.0.2: icmp_seq=2 ttl=64 time=0.116 ms
```

Stop the program and ping again: the network is gone. After each restart of `softwire`, run `rooms.sh wire` again, because the interfaces are new.

**Why.** The kernel's part ends at the interface. Every one of these packets existed for a moment only in your `Bytes`. The length needs no thought: one `read`, one packet, one `write`. Packets have borders, unlike TCP.

## Step 3: Look inside

**Goal:** one line of text for each packet.

Add the include `"nk/packet.hpp"` and this function above `carry`:

```cpp
std::string describe(const nk::Bytes& packet) {
  try {
    nk::ByteReader in(packet);
    const auto ip = nk::Ipv4Header::parse(in);
    return ip.src.to_string() + " > " + ip.dst.to_string() + " protocol " +
           std::to_string(ip.protocol) + " ttl " + std::to_string(ip.ttl) + ", " +
           std::to_string(packet.size()) + " bytes";
  } catch (const nk::ParseError&) {
    return "";   // not IPv4: carried like everything else, but not worth a line
  }
}
```

At the end of `carry`:

```cpp
  const std::string text = describe(packet);
  if (!text.empty()) std::cout << "carried " << text << std::endl;
```

**Run it:** start, `rooms.sh wire`, one ping.

```text
carried 10.5.0.1 > 10.5.0.2 protocol 1 ttl 64, 84 bytes
carried 10.5.0.2 > 10.5.0.1 protocol 1 ttl 64, 84 bytes
```

**Why.** Protocol 1 is ICMP. The two directions use the same function, because a cable does not know which end is which. Packets that are not IPv4 are carried without a word. On the Pi that is mostly IPv6 housekeeping.

## Step 4: Lights and a plug

**Goal:** the breadboard shows the state, and the button changes it.

The program now has a state (`plugged_`) and more descriptors: the button, a timer that ends the blink, and the signals. Put them into a class. Its destructor takes every descriptor out of the loop again with `EventLoop::remove` (module 13), before the members close them. These includes are new:

```cpp
#include <chrono>
#include <csignal>
#include <cstdint>

#include "nk/bench.hpp"
#include "nk/signals.hpp"
#include "nk/timer.hpp"
```

Remove the old `carry`, keep `open_end` and `describe`, and add below them:

```cpp
class SoftWire {
 public:
  SoftWire(nk::EventLoop& loop, nk::Bench& bench)
      : loop_(loop), bench_(bench), left_(open_end("tunL")), right_(open_end("tunR")) {
    loop_.add(left_.get(), EPOLLIN, [this](std::uint32_t) { carry(left_.get(), right_.get()); });
    loop_.add(right_.get(), EPOLLIN, [this](std::uint32_t) { carry(right_.get(), left_.get()); });
    loop_.add(blink_.fd(), EPOLLIN, [this](std::uint32_t) {
      blink_.acknowledge();
      bench_.yellow->set(false);
    });
    loop_.add(bench_.button->fd(), EPOLLIN, [this](std::uint32_t) { on_button(); });
    show_plug();
  }

  ~SoftWire() {
    for (const int fd : {left_.get(), right_.get(), blink_.fd(), bench_.button->fd()}) loop_.remove(fd);
    bench_.green->set(false);
    bench_.yellow->set(false);
    bench_.red->set(false);
  }

 private:
  void carry(int from, int to) {
    nk::Bytes packet(65536);
    const ssize_t got = ::read(from, packet.data(), packet.size());   // always: an unread packet
    if (got < 0) nk::throw_errno("read");                             // would wake us for ever
    packet.resize(static_cast<std::size_t>(got));

    const std::string text = describe(packet);
    if (!plugged_) {
      if (!text.empty()) std::cout << "lost    " << text << std::endl;
      return;
    }
    // EIO: the other end is not switched on yet. A real cable would lose the packet, too.
    if (::write(to, packet.data(), packet.size()) < 0 && errno != EIO) nk::throw_errno("write");
    if (text.empty()) return;
    std::cout << "carried " << text << std::endl;
    bench_.yellow->set(true);
    blink_.arm(std::chrono::milliseconds(40));
  }

  void on_button() {
    while (const auto event = bench_.button->read_event()) {
      if (!event->pressed) continue;
      plugged_ = !plugged_;
      show_plug();
    }
  }

  void show_plug() {
    bench_.green->set(plugged_);
    bench_.red->set(!plugged_);
    std::cout << (plugged_ ? "plugged in" : "unplugged") << std::endl;
  }

  nk::EventLoop& loop_;
  nk::Bench& bench_;
  nk::UniqueFd left_, right_;
  nk::TimerFd blink_;
  bool plugged_ = true;
};
```

The keyboard as a button. You know this from module 13: `open_bench()` says `simulated` when there is no breadboard, and then the button is an `nk::FakeInput` from module 03. Its `press()` and `release()` play the finger. With a real button this function is never called.

```cpp
// Without a real button, Enter presses the simulated one.
void add_keyboard(nk::EventLoop& loop, nk::Bench& bench) {
  try {
    loop.add(0, EPOLLIN, [&](std::uint32_t) {
      char text[64];
      if (::read(0, text, sizeof text) <= 0) return loop.remove(0);
      auto& button = static_cast<nk::FakeInput&>(*bench.button);
      button.press();
      button.release();
    });
  } catch (const std::system_error&) {   // standard input is a file or /dev/null
  }
}
```

And the new `main`:

```cpp
int main() {
  try {
    nk::SignalFd signals{SIGINT, SIGTERM};
    nk::Bench bench = nk::open_bench();
    nk::EventLoop loop;
    loop.add(signals.fd(), EPOLLIN, [&](std::uint32_t) { signals.read_signal(); loop.stop(); });
    if (bench.simulated) add_keyboard(loop, bench);
    SoftWire wire(loop, bench);
    loop.run();
  } catch (const std::exception& problem) {
    std::cerr << "softwire: " << problem.what() << "\n";
    return 1;
  }
}
```

**Run it:**

```text
$ sudo ./softwire
plugged in
```

Then `rooms.sh wire` and a ping: the yellow LED blinks. Press the button: red. Ping again:

```text
unplugged
lost    10.5.0.1 > 10.5.0.2 protocol 1 ttl 64, 84 bytes
```

**Why.**

- In `carry` the `read` comes **before** the question whether the cable is plugged in. If we did not read, the packet would stay in the queue, the level-triggered loop would report it again and again, and one CPU core would run at full speed for nothing.
- One packet passes in microseconds. No eye can see that, so the timer keeps the yellow LED on for 40 ms. If the next packet comes earlier, `arm` starts the time again. During heavy traffic the LED stays on.
- A cable can be plugged in and still carry nothing. That is why green and yellow are two LEDs.

> **Pi 4B limit:** The LEDs are on the Pi's own pins, and the program runs as root for the interfaces. Root may use `/dev/gpiochip0` as well, so nothing special is needed. A device in the field should not run like this; module 18's `setcap` is the first step to fewer rights.

## Step 5: Pull the plug on TCP

**Goal:** watch TCP keep its promise.

Start a listener in `right`, in a third window or in the background:

```text
$ sudo ip netns exec right nc -l -p 9000
```

And a sender in `left`:

```text
$ sudo ip netns exec left nc 10.5.0.2 9000
temp=21.50
```

The line appears on the other side. Now press the button (red), type `temp=21.75` and Enter. Nothing arrives. Wait about five seconds, then press the button again. The second reading appears, although you did nothing. The log of `softwire`:

```text
unplugged
lost    10.5.0.1 > 10.5.0.2 protocol 6 ttl 64, 63 bytes
lost    10.5.0.1 > 10.5.0.2 protocol 6 ttl 64, 63 bytes
lost    10.5.0.1 > 10.5.0.2 protocol 6 ttl 64, 63 bytes
lost    10.5.0.1 > 10.5.0.2 protocol 6 ttl 64, 63 bytes
lost    10.5.0.1 > 10.5.0.2 protocol 6 ttl 64, 63 bytes
plugged in
carried 10.5.0.1 > 10.5.0.2 protocol 6 ttl 64, 63 bytes
carried 10.5.0.2 > 10.5.0.1 protocol 6 ttl 64, 52 bytes
```

**Why.** Protocol 6 is TCP. The same 63 bytes are sent again and again until the other side confirms them. The pauses get longer each time, so after a long interruption it can take a while until TCP tries again. Your backoff in module 14 follows the same idea. If you do the same with `nc -u`, the reading is lost for good.

## Step 6: A cable is not a router

**Goal:** see what is still missing.

```text
$ sudo ip netns exec left ping -c 1 -t 1 10.5.0.2
64 bytes from 10.5.0.2: icmp_seq=1 ttl=64 time=0.066 ms
```

A TTL of 1 is enough, and the answer arrives with 64. Nobody counted down. Both rooms are in one network, 10.5.0.0/24, and your program passes everything on without reading an address.

A router would have to look at the receiver, choose a direction, lower the TTL and repair the checksum. It would also have to say no: to damaged packets, to unknown networks, to packets without time to live. That is your lab.

Clean up with Ctrl-C and `sudo bash rooms.sh down`. The finished program is in `~/course/code/m19-pi-router/tutorial/softwire.cpp`.

## What you practised

- Creating TUN devices and moving them into other namespaces while the program runs.
- Always reading what is ready, even if you then throw it away.
- Treating `EIO` as "not plugged in" and not as a disaster.
- Showing something fast on a slow LED with a timer.
