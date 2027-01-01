# Tutorial: the temperature desk

You are going to build `temp_desk`, a server that hands out temperature readings. A visitor connects, presses Enter, and gets a reading. The LEDs show what the desk is doing. While the button is held down, the desk turns away whoever arrives:

| LED | Means here |
|---|---|
| green | the desk is free |
| yellow | somebody is being served |
| red | the last visit went wrong |

At the end your laptop is the visitor. In module 07 the Pi reported to the laptop whenever it liked. Now it answers when it is asked.

You need:

- The breadboard from module 05, with nothing new to wire, and no `sudo`.
- Two SSH windows, A for the desk and B for the visitors.
- For step 6 a laptop in the same network, with `nc` (on Windows `ncat`, from the free program Nmap). Without one, step 6 has a way for the Pi alone.

> **Safety:** Compare before you start: red on GPIO17 (pin 11), yellow on GPIO27 (pin 13), green on GPIO22 (pin 15), each behind its 330 Ω resistor, button on GPIO23 (pin 16), ground rail on pin 14. The sensor on pins 1, 3, 5 and 9. If you have to move a wire, `sudo poweroff` and unplug first.

**No breadboard at hand?** Put `NK_SIM=1` in front of the program, as in `NK_SIM=1 ./temp_desk`. The LEDs then become lines such as `[green] ON`. The outputs below were made that way. On your board you don't get those lines, because you have the LEDs, and your temperatures are real.

Work in your own file:

```text
pi@sentinel:~ $ mkdir -p ~/bench
pi@sentinel:~ $ cd ~/bench
pi@sentinel:~/bench $ nano temp_desk.cpp
```

After **every** change, save and compile with this command. It should print nothing:

```sh
g++ -std=c++20 -Wall -Wextra -Wpedantic -g -I ~/course/code/netkit/include temp_desk.cpp -o temp_desk
```

A desk that is running doesn't change when you compile. It stays the old one, and it keeps the port. So from step 3 on, every change goes like this: **Ctrl-C in window A, compile, start it again in A, and only then visit it from B.**

The finished version is `~/course/code/m08-tcp-servers/tutorial/temp_desk.cpp`, in case you get lost.

## Step 1: Open the desk for one visitor

**Goal.** A server that greets one visitor and ends. The includes are right for all steps:

```cpp
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include <array>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <exception>
#include <iomanip>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>

#include "nk/address.hpp"
#include "nk/bench.hpp"
#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/ipv4.hpp"
#include "nk/tcp.hpp"
#include "nk/unique_fd.hpp"

using namespace std::chrono_literals;

struct Place {
  nk::Ipv4Addr ip;
  std::uint16_t port;
};

std::optional<Place> parse_place(std::string_view ip_text, std::string_view port_text) {
  const auto ip = nk::Ipv4Addr::parse(ip_text);
  std::uint16_t port = 0;   // from_chars refuses what does not fit, such as 70000
  const char* const end = port_text.data() + port_text.size();
  const auto [stopped_at, error] = std::from_chars(port_text.data(), end, port);
  if (!ip || error != std::errc{} || stopped_at != end || port == 0) return std::nullopt;
  return Place{*ip, port};
}

nk::UniqueFd open_desk(const Place& place) {
  sockaddr_in mine{};
  mine.sin_family = AF_INET;
  mine.sin_port = htons(place.port);
  mine.sin_addr.s_addr = htonl(place.ip.value);

  nk::UniqueFd fd(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!fd) nk::throw_errno("socket");
  const int on = 1;
  if (::setsockopt(fd.get(), SOL_SOCKET, SO_REUSEADDR, &on, sizeof on) != 0) {
    nk::throw_errno("SO_REUSEADDR");
  }
  const std::string what = "bind " + place.ip.to_string() + ":" + std::to_string(place.port);
  if (::bind(fd.get(), reinterpret_cast<const sockaddr*>(&mine), sizeof mine) != 0) {
    nk::throw_errno(what);
  }
  if (::listen(fd.get(), 64) != 0) nk::throw_errno("listen");
  return fd;
}

void say(int fd, const std::string& text) { nk::send_all(fd, nk::as_bytes(text)); }
```

And `main`:

```cpp
int main(int argc, char** argv) {
  const auto place = argc == 1   ? parse_place("127.0.0.1", "5080")
                     : argc == 3 ? parse_place(argv[1], argv[2])
                                 : std::nullopt;
  if (!place) {
    std::cerr << "usage: temp_desk [ADDRESS PORT]\n";
    return 2;
  }
  try {
    const nk::UniqueFd door = open_desk(*place);
    std::cout << "the desk is open at " << place->ip.to_string() << ":" << place->port << std::endl;

    nk::SocketAddress peer;
    peer.length = sizeof peer.storage;
    const nk::UniqueFd visitor(::accept4(door.get(), reinterpret_cast<sockaddr*>(&peer.storage),
                                         &peer.length, SOCK_CLOEXEC));
    if (!visitor) nk::throw_errno("accept");
    std::cout << peer.to_string() << " is here" << std::endl;
    say(visitor.get(), "Hello.\n");
  } catch (const std::exception& problem) {
    std::cerr << "temp_desk: " << problem.what() << "\n";
    return 1;
  }
}
```

**Run it.** First with a typing mistake in the address, then properly:

```text
pi@sentinel:~/bench $ NK_SIM=1 ./temp_desk 10.0.0 5080
usage: temp_desk [ADDRESS PORT]
pi@sentinel:~/bench $ NK_SIM=1 ./temp_desk
the desk is open at 127.0.0.1:5080
127.0.0.1:34204 is here
```

While it waits, visit it from window B. `-d` makes `nc` end when the server hangs up:

```text
pi@sentinel:~/bench $ nc -d 127.0.0.1 5080
Hello.
```

**Why.** `open_desk` is lessons 1 and 9 in one function: socket, option, bind, listen.

The first run is the more interesting one. `10.0.0` is no address, and `parse_place` says so. If we had ignored that, a zero would be left in the form, and zero means `0.0.0.0`. A typing mistake would open the desk to everybody in the network. When something goes wrong, a server should end up **closed**.

Without arguments the desk is at 127.0.0.1, so only the Pi itself gets in. That is the default from lesson 6.

## Step 2: Stay open

**Goal.** Serve one visitor after the other. In `main`, put `while (true) {` in front of the line `nk::SocketAddress peer;`, and a closing brace behind the line with `Hello`:

```cpp
    while (true) {
      nk::SocketAddress peer;
      peer.length = sizeof peer.storage;
      const nk::UniqueFd visitor(::accept4(door.get(), reinterpret_cast<sockaddr*>(&peer.storage),
                                           &peer.length, SOCK_CLOEXEC));
      if (!visitor) nk::throw_errno("accept");
      std::cout << peer.to_string() << " is here" << std::endl;
      say(visitor.get(), "Hello.\n");
    }
```

**Run it.** The desk of step 1 has ended by itself. Compile, start the new one in A, and visit it twice from B, as in step 1. Then press Ctrl-C in window A, and start it again at once:

```text
pi@sentinel:~/bench $ NK_SIM=1 ./temp_desk
the desk is open at 127.0.0.1:5080
127.0.0.1:34208 is here
127.0.0.1:34590 is here
^C
pi@sentinel:~/bench $ NK_SIM=1 ./temp_desk
the desk is open at 127.0.0.1:5080
```

**Why.** `visitor` is made inside the loop, so the closing brace hangs up. `door` is outside and stays.

The desk hung up first both times, so two notes lie in the kernel (lesson 8). The restart works all the same, because `open_desk` had the option from the first version on.

## Step 3: Hand out readings

**Goal.** Press Enter, and you get a fresh reading. (Wait for it before you press Enter again. The desk gives one reading for everything that arrives together.) Put two functions above `main`:

```cpp
// For example: "temperature 21.0 C\n"
std::string reading_text(nk::Bench& bench) {
  const nk::Reading reading = bench.temperature->read();
  std::ostringstream text;
  text << reading.metric << ' ' << std::fixed << std::setprecision(1) << reading.value << ' '
       << reading.unit << '\n';
  return text.str();
}

void serve(int fd, nk::Bench& bench) {
  say(fd, "Press Enter for a reading, Ctrl-C to leave.\n");
  std::array<std::uint8_t, 64> buffer;
  while (nk::recv_some(fd, buffer) > 0) say(fd, reading_text(bench));
}
```

In `main`, open the breadboard in the line above `door`:

```cpp
    nk::Bench bench = nk::open_bench();
```

And replace the line that says `Hello` by these two:

```cpp
      serve(visitor.get(), bench);
      std::cout << peer.to_string() << " has left" << std::endl;
```

**Run it.** The desk of step 2 is still running. Stop it with Ctrl-C, compile, and start the new one. Visit it from window B, this time without `-d`, because now you have something to type. Press Enter twice, and between the two put a finger on the sensor. Ctrl-C ends the visit:

```text
pi@sentinel:~/bench $ nc 127.0.0.1 5080
Press Enter for a reading, Ctrl-C to leave.

temperature 21.0 C

temperature 21.2 C
^C
```

The empty lines are your own Enter key. Window A:

```text
pi@sentinel:~/bench $ NK_SIM=1 ./temp_desk
the desk is open at 127.0.0.1:5080
127.0.0.1:34594 is here
127.0.0.1:34594 has left
```

**Why.** `recv_some` returns 0 when the visitor has hung up, and that ends the `while`.

We never look at *what* the visitor has typed. Whatever comes counts as "a reading, please". That is a shortcut, taken on purpose: TCP is a stream, so two quick presses of Enter may arrive together, and earn one reading (module 07, lesson 6). In the lab you will take whole lines.

Leave this desk running. Step 4 begins with it.

## Step 4: Survive a rude visitor

**Goal.** No visitor can end the desk. First, let one do it. The desk from step 3 is running in A. In B:

```text
$ bash -c 'exec 3<>/dev/tcp/127.0.0.1/5080; sleep 1'
```

This one never reads the greeting, and leaves. Window A:

```text
pi@sentinel:~/bench $ NK_SIM=1 ./temp_desk
the desk is open at 127.0.0.1:5080
127.0.0.1:59644 is here
temp_desk: recv: Connection reset by peer
```

The desk is gone. You know the repair from lesson 7. In `main`, give each visit its own `try`. These lines take the place of the two from step 3:

```cpp
      try {
        serve(visitor.get(), bench);
        std::cout << peer.to_string() << " has left" << std::endl;
      } catch (const std::exception& problem) {
        std::cout << peer.to_string() << " dropped: " << problem.what() << std::endl;
      }
```

And set a limit against the silent ones, as the first line in `serve`:

```cpp
  nk::set_io_timeout(fd, 10s);
```

One more kind of rudeness is left. A connection can break off while it still waits on the bench. Then `accept4` reports `ECONNABORTED`, and that is no reason to close the desk, and neither is `EINTR` (lesson 7). These lines take the place of `if (!visitor) nk::throw_errno("accept");`:

```cpp
      if (!visitor) {
        if (errno == EINTR || errno == ECONNABORTED) continue;   // lesson 7: not the door's fault
        nk::throw_errno("accept");
      }
```

`continue` goes back to the top of the loop, and there `peer` gets a fresh length.

**Run it.** Compile, and start the desk in A. Send the rude visitor again. Then connect with `nc 127.0.0.1 5080`, and keep your hands still for ten seconds:

```text
pi@sentinel:~/bench $ NK_SIM=1 ./temp_desk
the desk is open at 127.0.0.1:5080
127.0.0.1:59654 is here
127.0.0.1:59654 dropped: recv: Connection reset by peer
127.0.0.1:59658 is here
127.0.0.1:59658 dropped: recv: Resource temporarily unavailable
```

The desk has hung up, but `nc` in window B may still sit there and wait for your keyboard. Ctrl-C ends it.

You won't see `ECONNABORTED` here, because it is rare. We made `accept4` fail with it once, with a feature of `strace`. The desk stayed open and served the next visitor.

**Why.** Whose problem was it? Both times the visitor's. So the error costs one visit, and not the desk. `accept4` is still outside the inner `try`: with any other error of the door, the desk ends and says why.

## Step 5: Lights and a button

**Goal.** The breadboard shows the state of the desk, and a button that is held down keeps new visitors out. Four small changes.

At the top of the loop, above `nk::SocketAddress peer;`:

```cpp
      bench.yellow->set(false);
      bench.green->set(true);
```

Below the closing brace of `if (!visitor) { … }`:

```cpp
      bench.green->set(false);
      bench.yellow->set(true);
```

For red, the new `try` and `catch`:

```cpp
      try {
        serve(visitor.get(), bench);
        bench.red->set(false);
        std::cout << peer.to_string() << " has left" << std::endl;
      } catch (const std::exception& problem) {
        bench.red->set(true);
        std::cout << peer.to_string() << " dropped: " << problem.what() << std::endl;
      }
```

And the button, at the very top of `serve`:

```cpp
  if (bench.button->pressed()) {
    say(fd, "The desk is closed.\n");
    return;
  }
```

**Run it.** Stop the old desk with Ctrl-C, compile, and start the new one. Send the rude visitor, and then a polite one who takes one reading and leaves:

```text
pi@sentinel:~/bench $ NK_SIM=1 ./temp_desk
the desk is open at 127.0.0.1:5080
[green] ON
[green] off
[yellow] ON
127.0.0.1:49438 is here
[red] ON
127.0.0.1:49438 dropped: recv: Connection reset by peer
[yellow] off
[green] ON
[green] off
[yellow] ON
127.0.0.1:51470 is here
[red] off
127.0.0.1:51470 has left
[yellow] off
[green] ON
```

Now the button. Nobody can press a simulated one, so this needs the real board. (Without one, go on with "Why".) Stop the desk with Ctrl-C, and start it **without** `NK_SIM=1`, as `./temp_desk`. Hold the button down, and connect from B with `nc -d 127.0.0.1 5080`. Expected on the Pi: `nc` prints `The desk is closed.`, and the desk hangs up.

**Why.** Follow red in the output. It comes on when the rude visitor is dropped, and it is **still on** while the next one is being served. It goes off when that visit has *ended* well. So red means "the last visit that is over went wrong". Decide such things on purpose, and write them down, because somebody will ask.

The desk asks the button once, when a visitor arrives. Whoever sits at the desk already is served to the end, whatever you do with the button. And no message from the network can talk the button out of it: whoever wants to press it must stand in the room. Many devices use that on purpose, for example for "reset to factory settings".

> **Pi 4B limit:** Press Ctrl-C while the desk is free, and green may stay on. Nobody has switched it off, and what a pin does after its program has ended depends on the version of the kernel (module 03). The next start puts that right. A device that shows "free" and has no program any more is a fault that you take care of in module 14, with signals.

## Step 6: Let the laptop in

**Goal.** Your laptop gets a reading. No new code: `main` takes the address and the port already.

**No laptop at hand?** The tunnel and the open way need a second machine, so leave them out, and the first experiment too. Leave the desk at 127.0.0.1 (if it isn't running, start it in A as in step 5), and go on at "Now three experiments" with the second one. Window B plays the laptop, with `nc 127.0.0.1 5080`, and a third SSH window, C, is the second visitor.

First the safe way, the tunnel from lesson 6. The desk stays at 127.0.0.1. If it isn't running, start it in A as in step 5. On the laptop, in two windows:

```text
laptop $ ssh -N -L 5080:127.0.0.1:5080 pi@sentinel.local
```

```text
laptop $ nc 127.0.0.1 5080
```

When you have your reading, end both with Ctrl-C. Then the open way:

> **Safety:** The next command lets everybody in your network read the temperature and occupy the desk. There is no password and no encryption. Do it at home only, never forward the port in your router, and stop the desk afterwards.

Stop the desk in window A with Ctrl-C, or the new one finds the port taken. You need `PI-ADDRESS`, as in module 06 (`ip -br addr`). Start the desk at all addresses:

```text
pi@sentinel:~/bench $ NK_SIM=1 ./temp_desk 0.0.0.0 5080
the desk is open at 0.0.0.0:5080
[green] ON
[green] off
[yellow] ON
192.168.1.23:37436 is here
192.168.1.23:37436 has left
[yellow] off
[green] ON
```

On the laptop:

```text
laptop $ nc 192.168.1.50 5080
Press Enter for a reading, Ctrl-C to leave.

temperature 21.0 C
^C
```

(This run comes from the practice network. In yours the addresses are different.)

**Now three experiments:**

1. Compare the address that window A shows for the laptop, once through the tunnel and once directly. Why are they different?
2. Stay connected from the laptop, and connect from window B as well. The second visitor doesn't even get the greeting. Which LED tells you why?
3. Do nothing at either end. How long does it take until the second one gets its greeting?

The answers are in lessons 6, 10 and 11: through the tunnel it is SSH that calls, from inside the Pi. Yellow is on, because the desk is busy with the laptop. And after ten seconds the laptop is dropped.

Stop the desk with Ctrl-C when you have finished.

## What you built

A server that opens its door, serves one visitor after the other, survives the rude and the silent ones, and shows its state on three LEDs. The part that opens the door and the part that calls in the next visitor will be the same in every server. In the lab they become your library, and on top of it you build a server that takes real commands. It starts in the course folder:

```sh
cd ~/course/code
```
