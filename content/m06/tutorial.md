# Tutorial: link_lights, a network check you can see

You are going to build `link_lights`. It watches one network interface and shows on your three LEDs how far a reading could travel:

| LED | Meaning | Checked with |
|---|---|---|
| red | no link | `/sys/class/net/<interface>/carrier` |
| yellow | link, but no router known | `/proc/net/route` |
| green | link and router | both |

Why LEDs? Because of the Pi 4B itself. It has no screen, and you reach it through the very network that you want to test. When the network fails, your SSH window is the first thing to go silent. The LEDs are the only part of the device that can still tell you something. Sentinel will use the same three colours.

You need the circuit from module 03 (red GPIO17, yellow GPIO27, green GPIO22, button GPIO23) and about 35 minutes. No `sudo`: your user is in the `gpio` group, and the files in `/sys` and `/proc` are readable by everyone.

**Without the breadboard:** put `NK_SIM=1` in front of the command. The LEDs become lines of text, as in the outputs below.

## Step 1: Do it by hand

**Goal:** know the answers before you write the program.

```text
$ cat /sys/class/net/eth0/carrier
1
$ cat /proc/net/route
Iface   Destination  Gateway   Flags  ...
eth0    00000000     0101A8C0  0003   ...
eth0    0001A8C0     00000000  0001   ...
```

If your Pi uses Wi-Fi, take `wlan0` in this tutorial wherever you see `eth0`.

**Why.** A signal arrives, so the link is up. The first route has the destination `00000000`, "everything else", and its flags are `3`. Flags are single bits, as in module 04: bit `0x1` means "in use", bit `0x2` means "goes through a gateway". The second route has only `0x1`: neighbours are reached directly.

## Step 2: Is there a link?

**Goal:** a program that reads `carrier`, and survives when that is not possible.

Create the file in your own folder:

```text
$ mkdir -p ~/bench && cd ~/bench
$ nano link_lights.cpp
```

```cpp
#include <fstream>
#include <iostream>
#include <string>

// carrier is "1" when a signal arrives. Reading it fails when the interface is switched off or
// does not exist; for our purpose that is the same as no link.
bool has_carrier(const std::string& interface) {
  std::ifstream file("/sys/class/net/" + interface + "/carrier");
  int value = 0;
  return file >> value && value == 1;
}

int main(int argc, char** argv) {
  if (argc < 2) {
    std::cerr << "usage: link_lights INTERFACE [SECONDS]\n";
    return 2;
  }
  const std::string interface = argv[1];
  std::cout << "link: " << (has_carrier(interface) ? "yes" : "no") << "\n";
}
```

**Run it:**

```text
$ g++ -std=c++20 -Wall -Wextra -Wpedantic -I ~/course/code/netkit/include \
    link_lights.cpp -o link_lights
$ ./link_lights eth0
link: yes
$ ./link_lights nope
link: no
```

**Why.** `file >> value` is false if the file did not open **or** if the read failed. One check covers a wrong name, an interface that is switched off, and nonsense in the file. Only a clean `1` counts as a link. When you check whether something works, let every doubt mean "no".

## Step 3: Is there a router?

**Goal:** find the default route of this interface.

Add these includes at the top:

```cpp
#include <charconv>
#include <cstdint>
#include <optional>
#include <sstream>
#include <string_view>
```

Put these functions below `has_carrier`. The first one is the same as in lesson 4:

```cpp
std::optional<std::uint32_t> parse_hex(std::string_view text) {
  std::uint32_t value = 0;
  const char* const end = text.data() + text.size();
  const auto [stopped_at, error] = std::from_chars(text.data(), end, value, 16);
  if (error != std::errc{} || stopped_at != end) return std::nullopt;
  return value;
}

// Does this interface have a default route? Column 1 is the interface, column 2 the
// destination, column 4 the flags. Flag bit 0x2 means "goes through a gateway".
bool has_router(const std::string& interface) {
  std::ifstream table("/proc/net/route");
  std::string line;
  std::getline(table, line);
  while (std::getline(table, line)) {
    std::istringstream columns(line);
    std::string name, destination, gateway, flags;
    columns >> name >> destination >> gateway >> flags;
    if (name == interface && destination == "00000000" && (parse_hex(flags).value_or(0) & 0x2) != 0) {
      return true;
    }
  }
  return false;
}
```

And one more line at the end of `main`:

```cpp
  std::cout << "router: " << (has_router(interface) ? "yes" : "no") << "\n";
```

**Run it:** compile as before.

```text
$ ./link_lights eth0
link: yes
router: yes
```

**Why.** The comparison `name == interface` matters on a Pi with a cable **and** Wi-Fi. Each has its own default route. Without the comparison, the program would report a router for `eth0` while only `wlan0` has one.

The flags are tested with `&`, not with `==`. Other bits may be set too, and we do not care about them.

## Step 4: Two answers become one state

**Goal:** give the situation a name, so that the rest of the program deals with one value.

Add above `main`:

```cpp
enum class LinkState { NoLink, NoRouter, Ready };

std::string describe(LinkState state) {
  switch (state) {
    case LinkState::NoLink: return "no link";
    case LinkState::NoRouter: return "link, but no router";
    case LinkState::Ready: return "link and router";
  }
  return "?";
}

LinkState check(const std::string& interface) {
  if (!has_carrier(interface)) return LinkState::NoLink;
  if (!has_router(interface)) return LinkState::NoRouter;
  return LinkState::Ready;
}
```

Replace the two `std::cout` lines in `main` with one:

```cpp
  std::cout << interface << ": " << describe(check(interface)) << "\n";
```

**Run it:**

```text
$ ./link_lights eth0
eth0: link and router
```

**Why.** `check` asks in the order of the layers: link first, then the way out. The first "no" ends the search, because the later questions make no sense without the earlier ones. When the cable is pulled, the route can stay in the table for a few seconds. Asking for the carrier first keeps us from believing it.

## Step 5: Put it on the breadboard

**Goal:** watch the link all the time, show the state on the LEDs, and stop with the button.

Add these includes:

```cpp
#include <poll.h>

#include "nk/bench.hpp"
```

Add above `main`:

```cpp
void show(nk::Bench& bench, LinkState state) {
  bench.red->set(state == LinkState::NoLink);
  bench.yellow->set(state == LinkState::NoRouter);
  bench.green->set(state == LinkState::Ready);
}
```

And replace `main` with the final version:

```cpp
int main(int argc, char** argv) {
  if (argc < 2) {
    std::cerr << "usage: link_lights INTERFACE [SECONDS]\n";
    return 2;
  }
  const std::string interface = argv[1];
  int seconds_left = -1;   // negative: no limit
  if (argc > 2) {
    const std::string_view text = argv[2];
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), seconds_left);
    if (error != std::errc{} || end != text.data() + text.size() || seconds_left < 0) {
      std::cerr << "SECONDS must be a whole number\n";
      return 2;
    }
  }

  try {
    nk::Bench bench = nk::open_bench();
    std::optional<LinkState> shown;   // empty: nothing shown yet

    while (seconds_left != 0) {
      const LinkState now = check(interface);
      if (now != shown) {   // report changes only
        show(bench, now);
        std::cout << interface << ": " << describe(now) << std::endl;
        shown = now;
      }

      // Wait up to one second for the button. The wait is also our pause between two looks.
      pollfd waiter{bench.button->fd(), POLLIN, 0};
      if (::poll(&waiter, 1, 1000) > 0) {
        const auto event = bench.button->read_event();
        if (event && event->pressed) break;
      }
      if (seconds_left > 0) --seconds_left;
    }

    bench.red->set(false);
    bench.yellow->set(false);
    bench.green->set(false);
    std::cout << "lights off\n";
  } catch (const std::system_error& error) {
    std::cerr << "link_lights: " << error.what() << "\n";
    return 1;
  }
}
```

**Run it:**

```text
$ NK_SIM=1 ./link_lights eth0 3
[green] ON
eth0: link and router
[green] off
lights off
```

Then on the real circuit, without `NK_SIM=1` and without the seconds: `./link_lights eth0`. The green LED lights up. Press the button to stop.

**Why.**

- `shown` starts empty, so the first state is always reported. After that, only changes are. A log with one line per second would hide the one line that matters.
- `poll` from module 03 does two jobs. It waits for the button, and its limit of 1000 ms is the pause between two looks. A plain sleep would make the button react late.
- We look once a second. Files in `/sys` and `/proc` are not on the microSD card; the kernel makes them up when you read them. So reading them every second causes no wear.
- The LEDs are switched off before the program ends, because a pin's state after that is not guaranteed.

## Step 6: Break it

**Goal:** see all the colours.

Choose the case that fits you:

| Your setup | What to do | What you see |
|---|---|---|
| Pi on a cable, SSH through it | run `./link_lights eth0`, pull the cable | red; the SSH window freezes. Plug it in again: yellow for a few seconds, then green, and the window catches up |
| Pi on Wi-Fi, cable at hand | run `./link_lights eth0`, plug a cable from the router into the Pi | red, then yellow, then green; SSH keeps working |
| Pi on Wi-Fi, no cable | run `./link_lights eth0` | red all the time, which is correct |

In the practice network, pulling and replacing the cable gave this:

```text
[green] ON
eth0: link and router
[red] ON
[green] off
eth0: no link
[red] off
[yellow] ON
eth0: link, but no router
[yellow] off
[green] ON
eth0: link and router
```

**Why yellow?** The cable is in, but the Pi has no address yet. It is asking for one with DHCP. You are watching the answer from lesson 4 arrive. On some networks this is too quick to see.

**Why does SSH come back?** The conversation is TCP. What you typed into the frozen window was not confirmed, so it is sent again until it arrives. If the pause is too long, or if the Pi gets another address, the conversation is lost and you log in again.

Green does not mean "the internet works". It means that the Pi knows a router. The router's own cable could be out. Your LED will be able to answer the bigger question in module 11.

The finished program is in `~/course/code/m06-how-networks-work/tutorial/link_lights.cpp`.

## What you practised

- Reading the kernel's text files, and treating a failed read as an answer.
- Turning hex text into numbers, strictly: the whole text or nothing.
- Testing single bits with a mask.

In the lab you use the same care for something every later module needs: addresses and subnets as numbers.
