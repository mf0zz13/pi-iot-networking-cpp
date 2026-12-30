# Tutorial: link_lights, a network check that you can see

You are going to build `link_lights`. It watches one network interface, and shows on your breadboard how far a reading could travel from here:

| LED | Means | Asked where |
|---|---|---|
| red | no link | `/sys/class/net/<interface>/carrier` (lesson 2) |
| yellow | link, but no router known | `/proc/net/route` (lesson 8) |
| green | link and router | both |

Why LEDs? You reach the Pi through the very network that you want to check. If it fails, your SSH window is the first thing to fall silent. The LEDs are then the only part of the device that can still tell you something. Your finished device uses the same three colours.

You need the breadboard from module 03, with nothing new to wire, and no `sudo`: your user is in the group `gpio`, and everybody may read these two files.

> **Safety:** Compare before you start: red on GPIO17 (pin 11), yellow on GPIO27 (pin 13), green on GPIO22 (pin 15), each behind its 330 Ω resistor, button on GPIO23 (pin 16), ground rail on pin 14. If you have to move a wire, `sudo poweroff` and unplug first. A *network* cable you may pull while the Pi is running.

**No breadboard at hand?** Put `NK_SIM=1` in front of the program, as in `NK_SIM=1 ./link_lights eth0 3`. The LEDs then become lines such as `[red] ON`. The outputs below were made that way, in the practice network.

**Is your Pi on Wi-Fi?** Then take `wlan0` wherever you read `eth0`.

Work in your own file:

```text
pi@sentinel:~ $ mkdir -p ~/bench
pi@sentinel:~ $ cd ~/bench
pi@sentinel:~/bench $ nano link_lights.cpp
```

After **every** change, save and compile with this command. It should print nothing:

```sh
g++ -std=c++20 -Wall -Wextra -Wpedantic -g -I ~/course/code/netkit/include link_lights.cpp -o link_lights
```

The finished version is `~/course/code/m06-how-networks-work/tutorial/link_lights.cpp`, in case you get lost.

## Step 1: Ask by hand

**Goal.** Know the answers before you write the program.

```text
pi@sentinel:~/bench $ cat /sys/class/net/eth0/carrier
1
pi@sentinel:~/bench $ cut -f 1-4 /proc/net/route
Iface	Destination	Gateway 	Flags
eth0	00000000	0101A8C0	0003
eth0	0001A8C0	00000000	0001
```

**Why.** There is a signal, so there is a link. The second line of the table has the destination `00000000`, "everything else", and its flags are `3`. Flags are switches in a number, as in module 04: `0x1` means "in use", and `0x2` means "goes through a gateway". The last line has only `0x1`: neighbours are reached directly.

(`cut -f 1-4` shows the first four columns only.)

## Step 2: Is there a link?

**Goal.** A program that reads `carrier`, and has an answer even if that fails.

```cpp
#include <charconv>
#include <cstdint>
#include <exception>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

// carrier is "1" when a signal arrives. Reading it fails when the interface is switched off or
// does not exist; for our purpose that is the same as no link.
bool has_link(const std::string& interface) {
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
  std::cout << "link: " << (has_link(interface) ? "yes" : "no") << "\n";
}
```

**Run it.** Try an interface that doesn't exist, too:

```text
pi@sentinel:~/bench $ ./link_lights eth0
link: yes
pi@sentinel:~/bench $ ./link_lights nope
link: no
```

**Why.** `file >> value` counts as false if the file didn't open **or** if the reading failed. So one check covers a wrong name, an interface that is switched off, and nonsense in the file. Only a clean `1` is a link. Every doubt means "no".

(The list of includes is longer than this step needs. It is right for all steps up to 4.)

## Step 3: Is there a router?

**Goal.** Find the default route of *this* interface. Add these two functions below `has_link`. You know the first one from lesson 8:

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
  std::getline(table, line);   // column titles
  while (std::getline(table, line)) {
    std::istringstream columns(line);
    std::string name, destination, gateway, flags;
    columns >> name >> destination >> gateway >> flags;
    const bool through_gateway = (parse_hex(flags).value_or(0) & 0x2) != 0;
    if (name == interface && destination == "00000000" && through_gateway) return true;
  }
  return false;
}
```

And one more line at the end of `main`:

```cpp
  std::cout << "router: " << (has_router(interface) ? "yes" : "no") << "\n";
```

**Run it.**

```text
pi@sentinel:~/bench $ ./link_lights eth0
link: yes
router: yes
pi@sentinel:~/bench $ ./link_lights lo
link: yes
router: no
```

**Why.** The loopback always has a link, to itself, and never a router. That makes it a good test case that you can have at any time.

`name == interface` is there because a Pi with cable *and* Wi-Fi has two default routes. Without it, the program would report a router for `eth0` when only `wlan0` has one. And the flags are tested with `&`, not with `==`, because other switches may be on as well.

## Step 4: Two answers, one state

**Goal.** Give the situation a name, so that the rest of the program handles one value. Add this above `main`:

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
  if (!has_link(interface)) return LinkState::NoLink;
  if (!has_router(interface)) return LinkState::NoRouter;
  return LinkState::Ready;
}
```

In `main`, replace the two lines that print `link:` and `router:` with one:

```cpp
  std::cout << interface << ": " << describe(check(interface)) << "\n";
```

**Run it.**

```text
pi@sentinel:~/bench $ ./link_lights eth0
eth0: link and router
pi@sentinel:~/bench $ ./link_lights lo
lo: link, but no router
```

**Why.** `check` follows the checklist from lesson 1, from the bottom up, and the first "no" ends it. The order is no matter of taste. Lesson 9 showed that the route stays in the table for a while after the cable is out. If you asked for the router first, the program would light green on a dead cable.

## Step 5: Onto the breadboard

**Goal.** Keep watching, show the state on the LEDs, and stop with the button. First two more includes. `<poll.h>` goes above the others, and the library below them:

```cpp
#include <poll.h>
```

```cpp
#include "nk/bench.hpp"
```

Add this above `main`. The guard is the one from module 05:

```cpp
void show(nk::Bench& bench, LinkState state) {
  bench.red->set(state == LinkState::NoLink);
  bench.yellow->set(state == LinkState::NoRouter);
  bench.green->set(state == LinkState::Ready);
}

// Leaves the breadboard dark when the program ends, also after an exception.
class DarkAtTheEnd {
 public:
  explicit DarkAtTheEnd(nk::Bench& bench) : bench_(bench) {}
  ~DarkAtTheEnd() {
    try {
      bench_.red->set(false);
      bench_.yellow->set(false);
      bench_.green->set(false);
    } catch (const std::exception&) {
      // a destructor must not throw
    }
  }
  DarkAtTheEnd(const DarkAtTheEnd&) = delete;
  DarkAtTheEnd& operator=(const DarkAtTheEnd&) = delete;

 private:
  nk::Bench& bench_;
};

// Waits up to one second. The wait is also our pause between two looks at the network.
bool pressed_within_a_second(nk::InputPin& button) {
  pollfd waiter{button.fd(), POLLIN, 0};
  if (::poll(&waiter, 1, 1000) <= 0) return false;
  const auto event = button.read_event();
  return event && event->pressed;
}

int parse_seconds(std::string_view text) {
  int seconds = 0;
  const char* const end = text.data() + text.size();
  const auto [stopped_at, error] = std::from_chars(text.data(), end, seconds);
  if (error != std::errc{} || stopped_at != end || seconds < 1) {
    throw std::invalid_argument("give the number of seconds, such as 30");
  }
  return seconds;
}

// Without a number of seconds it runs until the button is pressed.
void run(const std::string& interface, std::optional<int> seconds) {
  nk::Bench bench = nk::open_bench();
  const DarkAtTheEnd guard(bench);
  std::optional<LinkState> shown;   // empty: nothing shown yet

  for (int i = 0; !seconds || i < *seconds; ++i) {
    const LinkState now = check(interface);
    if (now != shown) {   // report changes only
      show(bench, now);
      std::cout << interface << ": " << describe(now) << std::endl;
      shown = now;
    }
    if (pressed_within_a_second(*bench.button)) break;
  }
}
```

And this is the new `main`, in place of the old one:

```cpp
int main(int argc, char** argv) {
  if (argc < 2) {
    std::cerr << "usage: link_lights INTERFACE [SECONDS]\n";
    return 2;
  }
  try {
    std::optional<int> seconds;
    if (argc > 2) seconds = parse_seconds(argv[2]);
    run(argv[1], seconds);
  } catch (const std::exception& problem) {
    std::cerr << "link_lights: " << problem.what() << "\n";
    return 1;
  }
}
```

**Run it.** The number says for how many seconds:

```text
pi@sentinel:~/bench $ NK_SIM=1 ./link_lights eth0 3
[green] ON
eth0: link and router
[green] off
```

Then on the breadboard, without a limit: `./link_lights eth0`. Green lights up. Press the button, and it goes dark and ends. Without a TMP102 on the board you also get the line `No TMP102 …` from module 05. It doesn't matter here.

**Why.**

- `shown` is empty at first, so the first state always gets reported. After that, only changes do. A log with one equal line per second hides the one that counts.
- `poll` does two jobs. It waits for the button, and its limit of 1000 ms is the pause between two looks. With a sleep in its place, the button would react late.
- `!seconds || i < *seconds`: without a number the loop has no end, and only the button stops it.
- The files in `/sys` and `/proc` aren't on the microSD card. The kernel makes them up when you read them, so reading once a second wears nothing out.

> **Pi 4B limit:** Only one LED is lit at a time, about 4 mA. A device that shows its state day and night shouldn't need more light than its message.

## Step 6: Break it

**Goal.** See all three colours. Choose the row that fits:

| Your setup | Do this | Expected on the Pi |
|---|---|---|
| SSH through the cable | `./link_lights eth0`, then pull the network cable for 15 seconds | red within a second or two, and the SSH window freezes. Cable back in: a few seconds later yellow, then green, and the window catches up |
| SSH through Wi-Fi, cable at hand | `./link_lights eth0`, then plug a cable from the router into the Pi | red, then yellow, then green; SSH goes on working |
| Wi-Fi, no cable | `./link_lights eth0` | red all the time, and that is correct |

This is the practice network, with the software cable cut for five seconds:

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

Yellow stayed for eight seconds there. The DHCP program of that network isn't the one on your Pi, so the times on your board will be others.

**Why yellow?** The cable is in, and the Pi has no address yet. It is asking for one: the four messages of lesson 9. You are watching a lease arrive.

**Now pull the cable, and put it back at once.** Expected on the Pi: red for a few seconds, and then green, without yellow. NetworkManager waits about six seconds before it gives up the address (lesson 9). If the signal was back before that, it never let go of the route. If you see yellow after all, you weren't quick enough: the time that both sides need to agree on a speed counts too.

**Why does the SSH window come back?** It is a TCP conversation. What you typed into the frozen window was never confirmed, so it is sent again, until it arrives. If the pause is too long, or if the Pi gets another address, the conversation is lost, and you log in again.

Green doesn't mean "the internet works". It means that the Pi knows a router. Whether that one gets through to the world, your LED can answer in module 11.

## What you built

A program that says *where* it is stuck, and not only that something is wrong. That is worth more than it looks. When somebody calls you about a device in their cupboard, "the yellow one is on" saves you a journey.

In the lab you write what every later module needs: addresses and subnets as numbers, read as strictly as in lesson 5. It starts in the course folder:

```sh
cd ~/course/code
```
