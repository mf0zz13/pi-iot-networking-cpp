# Tutorial: link_lights, a network check that you can see

You are going to build `link_lights`. It watches one network interface, and shows on your breadboard how far a reading could travel from here:

| LED | Means | Asked where |
|---|---|---|
| red | no link | `/sys/class/net/<interface>/carrier` (lesson 2) |
| yellow | link, but no default route through a router | `/proc/net/route` (lesson 8) |
| green | link, and a default route through a router | both |

Why LEDs? You reach the Pi through the very network that you want to check. If it fails, your SSH window is the first thing to fall silent. The LEDs are then the only part of the device that can still tell you something. Your finished device uses the same three colours.

You need the breadboard from module 03, with nothing new to wire, and no `sudo`: your user is in the group `gpio`, and everybody may read these two files.

> **Safety:** Compare before you start: red on GPIO17 (pin 11), yellow on GPIO27 (pin 13), green on GPIO22 (pin 15), each behind its 330 Ω resistor, button on GPIO23 (pin 16), ground rail on pin 14. If you have to move a wire, `sudo poweroff` and unplug first. A *network* cable you may pull while the Pi is running.

**No breadboard at hand?** Put `NK_SIM=1` in front of the program, as in `NK_SIM=1 ./link_lights eth0 3`. The LEDs then become lines such as `[red] ON`. Nobody can press a simulated button, so always give a number of seconds, as here. The outputs below were made that way, in the practice network.

**Is your Pi on Wi-Fi?** Then take `wlan0` wherever you read `eth0`, in steps 1 to 5. In step 6 a table says which interface to watch. How you reach the Pi is one question, and which interface the LEDs show is another.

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
pi@sentinel:~/bench $ cut -f 1-4,8 /proc/net/route
Iface	Destination	Gateway 	Flags	Mask
eth0	00000000	0101A8C0	0003	00000000
eth0	0001A8C0	00000000	0001	00FFFFFF
```

**Why.** There is a signal, so there is a link. The second line of the table has the destination `00000000` and the mask `00000000`. Together they mean "everything else" (lesson 8). Its flags are `3`. Flags are switches in a number, as in module 04: `0x1` means "in use", and `0x2` means "goes through a gateway". The last line has only `0x1`: neighbours are reached directly.

(`cut -f 1-4,8` shows the first four columns and the eighth.)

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
// destination, column 4 the flags, column 8 the mask. Only 0.0.0.0 with an empty mask is
// "everything else". Flag bit 0x2 means "goes through a gateway".
bool has_router(const std::string& interface) {
  std::ifstream table("/proc/net/route");
  std::string line;
  std::getline(table, line);   // column titles
  while (std::getline(table, line)) {
    std::istringstream columns(line);
    std::string name, destination, gateway, flags, skipped, mask;
    columns >> name >> destination >> gateway >> flags >> skipped >> skipped >> skipped >> mask;
    const bool everything_else = destination == "00000000" && mask == "00000000";
    const bool through_gateway = (parse_hex(flags).value_or(0) & 0x2) != 0;
    if (name == interface && everything_else && through_gateway) return true;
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

`name == interface` is there because a Pi with cable *and* Wi-Fi has two default routes. Without it, the program would report a router for `eth0` when only `wlan0` has one. `everything_else` looks at the destination and the mask, because `0.0.0.0` with another mask is only a part of the world. And the flags are tested with `&`, not with `==`, because other switches may be on as well. `value_or(0)` gives the number in the `std::optional` if there is one, and 0 if it is empty. So nonsense in this column counts as "no gateway".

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

**Why.** `check` follows the checklist from lesson 1, from the bottom up, and the first "no" ends it. Both questions are needed. Lesson 9 showed that the route stays in the table for a while after the cable is out. A program that asked only for the router would light green on a dead cable.

And the order? It matters when both answers are "no", for example when the cable has been out for a minute and the route is gone as well. Asked in this order, the program says "no link", and you look at the cable. The other way round it would say "no router", and you would look for the fault in the wrong place.

## Step 5: Onto the breadboard

**Goal.** Keep watching, show the state on the LEDs, and stop with the button. First the new includes. These go above the others:

```cpp
#include <poll.h>

#include <cerrno>
#include <chrono>
```

And below them comes the library, with two short names for the clock:

```cpp
#include "nk/bench.hpp"

using namespace std::chrono_literals;
using std::chrono::steady_clock;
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

// Waits for the button, but not longer than until `end`. This is also our pause between two looks.
bool pressed_before(steady_clock::time_point end, nk::InputPin& button) {
  for (;;) {
    const auto left = std::chrono::ceil<std::chrono::milliseconds>(end - steady_clock::now());
    if (left <= 0ms) return false;
    pollfd waiter{button.fd(), POLLIN, 0};
    const int ready = ::poll(&waiter, 1, static_cast<int>(left.count()));
    if (ready < 0 && errno != EINTR) nk::throw_errno("poll");
    if (ready <= 0) continue;   // interrupted, or the time is over: work out again what is left
    if ((waiter.revents & POLLIN) == 0) throw std::runtime_error("the button can't be read any more");
    const auto event = button.read_event();
    if (event && event->pressed) return true;
  }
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

  auto next_look = steady_clock::now();
  for (int i = 0; !seconds || i < *seconds; ++i) {
    const LinkState now = check(interface);
    if (now != shown) {   // report changes only
      show(bench, now);
      std::cout << interface << ": " << describe(now) << std::endl;
      shown = now;
    }
    next_look += 1s;
    if (pressed_before(next_look, *bench.button)) break;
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
- `poll` does two jobs. It waits for the button, and its limit is the pause between two looks. With a sleep in its place, the button would react late.
- `next_look` is a deadline, as in module 03, lesson 9. It moves on by one second per round. If something interrupts `poll` (`EINTR`), or if you only let go of the button, the loop works out what is left, and waits for the rest. So 30 seconds stay 30 seconds.
- Any other error of `poll` becomes an exception. It must not pass for a second in which nothing happened. And `revents` is tested before the read, because `poll` also reports a broken descriptor (module 03, lesson 6).
- `!seconds || i < *seconds`: without a number the loop has no end, and only the button stops it.
- The files in `/sys` and `/proc` aren't on the microSD card. The kernel makes them up when you read them, so reading once a second wears nothing out.

> **Pi 4B limit:** Each state lights one LED, about 4 mA. (At a change the new one may go on just before the old one goes off, so for a moment there can be two.) A device that shows its state day and night shouldn't need more light than its message.

## Step 6: Break it

**Goal.** See all three colours. Choose the row that fits. End each run with the button before you start the next one, because a pin has only one owner.

**Without a breadboard**, write `NK_SIM=1 ./link_lights eth0 60` where the table has `./link_lights eth0`. It ends by itself after 60 seconds, and that leaves time for the cable and for the way back. In the last row, put `NK_SIM=1` in front of each run.

| Your setup | Do this | Expected on the Pi |
|---|---|---|
| SSH through the cable | `./link_lights eth0`, then pull the network cable for 15 seconds | red within a second or two, and the SSH window freezes. Cable back in: a few seconds later green, most likely with yellow before it, and the window catches up |
| SSH through Wi-Fi, cable at hand | `./link_lights eth0`, then plug a cable from the router into the Pi | red, then green, most likely with yellow in between; SSH goes on working |
| Wi-Fi, no cable | three runs: `./link_lights eth0 5`, then `./link_lights lo 5`, then `./link_lights wlan0 5` | red, because `eth0` has no signal. Then yellow, then green |

The run with `lo` works in every setup, and shows yellow for as long as you like: the loopback has a link, and never a router.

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

Yellow stayed for six seconds there. Your times will be others, because that network has another DHCP program than your Pi. It gives the address up at once, so five seconds were enough to see yellow. NetworkManager should wait for about six (lesson 9).

**What does yellow say?** Exactly what `check` tests: at this look there was a signal, and no default route through a router on this interface. After you have plugged in a cable, the likely reason is that the Pi has no address yet, and is asking for one with the four messages of lesson 9. But the program doesn't see them. `lo` is yellow too, and it has an address.

The program also looks only once a second. If the route comes back between two looks, red turns into green, and yellow never shows. That is no fault.

**If you have a cable, pull it once more, and put it back at once.** (On Wi-Fi alone, go on at "Green doesn't mean" below.) Let `link_lights` run again, as in your row of the table. Expected on the Pi: red for a few seconds, and then green, without yellow. By default NetworkManager waits six seconds before it takes the link for lost. If the signal was back before that, the route never left the table. If you see yellow after all, the signal was probably gone for longer: the time that both sides need to agree on a speed counts too.

**Why does the SSH window come back?** It is a TCP conversation. What you typed into the frozen window was never confirmed, so it is sent again, until it arrives. If the pause is too long, or if the Pi gets another address, the conversation is lost, and you log in again. Then type `cd ~/bench`, and press the button before you start the program anew: the old one may still hold the pins.

Green doesn't mean "the internet works". It means that the Pi knows a router. Whether that one gets through to the world, your LED can answer in module 11.

## What you built

A program that says *where* it is stuck, and not only that something is wrong. That is worth more than it looks. When somebody calls you about a device in their cupboard, "the yellow one is on" saves you a journey.

In the lab you write what every later module needs: addresses and subnets as numbers, read as strictly as in lesson 5. It starts in the course folder:

```sh
cd ~/course/code
```
