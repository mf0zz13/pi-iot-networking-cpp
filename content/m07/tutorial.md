# Tutorial: the Pi reports its temperature to your laptop

You are going to build `tempsend`. Every two seconds it reads the sensor and sends one line to your laptop. The three LEDs tell you how the conversation is going:

| LED | Means |
|---|---|
| yellow | calling, nobody has answered yet |
| green | connected |
| red | something broke |

Your finished device uses the same three meanings.

Two decisions come before the first line of code.

**The Pi calls, and the laptop waits.** `nc -l` on the laptop is all the server we need. Here, inside one network, it would also work the other way round. We let the Pi call because your finished device will have to. Its server is on the internet, and from there nobody gets through to a device at home (module 06, lesson 12).

**The line carries no clock time.** It looks like this: `n=1 up=0s temperature=21.4C button=up`. The part `up=` counts the seconds since the connection was made.

> **Pi 4B limit:** The Pi has no clock that keeps running without power. After a power cut its date is wrong until it has asked the network. A wrong time looks exactly like a right one, and so it is worse than none. We send a time from `steady_clock`, which only counts forward. The laptop knows what time it is, if somebody needs that.

You need:

- The breadboard from module 05, with nothing new to wire, and no `sudo`.
- A laptop in the same network, with `nc`. Linux and macOS have it. For Windows there is `ncat`, a part of the free program Nmap: use `ncat -l 9000`.
- `LAPTOP-ADDRESS`, as in module 06. Ask for it on the laptop, not in an SSH window: `ip -br addr` on Linux, `ipconfig getifaddr en0` (or `en1`) on macOS, `ipconfig` on Windows. We write 192.168.1.23. Put your own in its place.

If the laptop asks whether `nc` may accept connections, allow it for your private network only. **No laptop at hand?** Run `nc -l 9000` in a second SSH window, and use the address `127.0.0.1`.

**One `nc` for each run.** `nc -l 9000` takes a single call, and ends with it. So start it again before **every** run of `tempsend`. If you forget it, you get "Connection refused" and a red LED.

> **Safety:** Compare before you start: red on GPIO17 (pin 11), yellow on GPIO27 (pin 13), green on GPIO22 (pin 15), each behind its 330 Ω resistor, button on GPIO23 (pin 16), ground rail on pin 14. The sensor on pins 1, 3, 5 and 9. If you have to move a wire, `sudo poweroff` and unplug first.

**No breadboard at hand?** Put `NK_SIM=1` in front of the program, as in `NK_SIM=1 ./tempsend 192.168.1.23 9000`. The LEDs then become lines such as `[yellow] ON`. The outputs below were made that way, in the practice network. On your board you don't get those lines, because you have the LEDs, and your temperatures are real.

Work in your own file:

```text
pi@sentinel:~ $ mkdir -p ~/bench
pi@sentinel:~ $ cd ~/bench
pi@sentinel:~/bench $ nano tempsend.cpp
```

After **every** change, save and compile with this command. It should print nothing:

```sh
g++ -std=c++20 -Wall -Wextra -Wpedantic -g -I ~/course/code/netkit/include tempsend.cpp -o tempsend
```

The finished version is `~/course/code/m07-tcp-clients/tutorial/tempsend.cpp`, in case you get lost.

## Step 1: A frame, and one place for errors

**Goal.** Check the arguments, switch the LEDs, and show every error in red. The includes are right for all steps:

```cpp
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>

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
#include <thread>

#include "nk/bench.hpp"
#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/ipv4.hpp"
#include "nk/unique_fd.hpp"

using namespace std::chrono_literals;

struct Target {
  nk::Ipv4Addr ip;
  std::uint16_t port;
};

std::optional<Target> parse_target(std::string_view ip_text, std::string_view port_text) {
  const auto ip = nk::Ipv4Addr::parse(ip_text);
  std::uint16_t port = 0;   // from_chars refuses what does not fit, such as 70000
  const char* const end = port_text.data() + port_text.size();
  const auto [stopped_at, error] = std::from_chars(port_text.data(), end, port);
  if (!ip || error != std::errc{} || stopped_at != end || port == 0) return std::nullopt;
  return Target{*ip, port};
}

void show(nk::Bench& bench, bool red, bool yellow, bool green) {
  bench.red->set(red);
  bench.yellow->set(yellow);
  bench.green->set(green);
}
```

Below that comes the function that will grow, and `main`, which stays as it is until the end:

```cpp
void run(nk::Bench& bench, const Target& target) {
  show(bench, false, true, false);
  std::cout << "would call " << target.ip.to_string() << " port " << target.port << std::endl;
  std::this_thread::sleep_for(1s);
}

int main(int argc, char** argv) {
  const auto target = argc == 3 ? parse_target(argv[1], argv[2]) : std::nullopt;
  if (!target) {
    std::cerr << "usage: tempsend IP PORT\n";
    return 2;
  }
  try {
    nk::Bench bench = nk::open_bench();
    int exit_code = 0;
    try {
      run(bench, *target);
    } catch (const std::exception& problem) {
      std::cerr << "tempsend: " << problem.what() << "\n";
      show(bench, true, false, false);
      std::this_thread::sleep_for(3s);   // time to look at the red LED
      exit_code = 1;
    }
    show(bench, false, false, false);
    return exit_code;
  } catch (const std::exception& problem) {
    std::cerr << "breadboard: " << problem.what() << "\n";
    return 1;
  }
}
```

**Run it.** Once with a port that doesn't exist, and once properly:

```text
pi@sentinel:~/bench $ NK_SIM=1 ./tempsend 192.168.1.23 70000
usage: tempsend IP PORT
pi@sentinel:~/bench $ NK_SIM=1 ./tempsend 192.168.1.23 9000
[yellow] ON
would call 192.168.1.23 port 9000
[yellow] off
```

**Why.** `run` may throw from anywhere. The inner `catch` turns every exception into a red LED, and nothing else in the program has to think about it. The outer `catch` is for a breadboard that can't be opened. Then there are no LEDs to switch.

This program takes a number and no name. Names come in the lab, where you build that part properly.

## Step 2: Call the laptop

**Goal.** Yellow while calling, green when connected, red if it fails. Add `call` above `run`:

```cpp
nk::UniqueFd call(const Target& target) {
  sockaddr_in peer{};
  peer.sin_family = AF_INET;
  peer.sin_port = htons(target.port);
  peer.sin_addr.s_addr = htonl(target.ip.value);

  nk::UniqueFd fd(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!fd) nk::throw_errno("socket");
  const std::string what = "connect to " + target.ip.to_string();
  if (::connect(fd.get(), reinterpret_cast<const sockaddr*>(&peer), sizeof peer) != 0) {
    nk::throw_errno(what);
  }
  return fd;
}
```

And this is the new `run`:

```cpp
void run(nk::Bench& bench, const Target& target) {
  show(bench, false, true, false);
  const nk::UniqueFd fd = call(target);
  show(bench, false, false, true);
  std::cout << "connected" << std::endl;
  std::this_thread::sleep_for(3s);
}
```

**Run it.** First without `nc` on the laptop:

```text
pi@sentinel:~/bench $ NK_SIM=1 ./tempsend 192.168.1.23 9000
[yellow] ON
tempsend: connect to 192.168.1.23: Connection refused
[red] ON
[yellow] off
[red] off
```

Then start `nc -l 9000` on the laptop, and run it again:

```text
pi@sentinel:~/bench $ NK_SIM=1 ./tempsend 192.168.1.23 9000
[yellow] ON
[yellow] off
[green] ON
connected
[green] off
```

**Why.** On your board, yellow is only a flash here: the answer comes within milliseconds. If yellow stays on, you learn something as well:

| Yellow stays | Then | Look at |
|---|---|---|
| about 3 seconds | red, "No route to host" | the laptop's address; is it asleep? |
| more than 2 minutes | red, "Connection timed out" | no answer at all. Don't wait: Ctrl-C. Check the address, then the laptop's firewall |

`call` returns the `UniqueFd`, and `run` owns the connection from then on. If `connect` fails, the socket is closed on the way out.

Ctrl-C ends the program where it stands, and nobody switches the LEDs off. The next start puts that right.

## Step 3: Send readings, and lose the program

**Goal.** One line every two seconds. We build in the mistake from lesson 11 on purpose, to see it on real LEDs. Add these two functions above `run`:

```cpp
// For example: "n=1 up=0s temperature=21.4C button=up\n"
std::string make_line(nk::Bench& bench, int number, std::chrono::seconds uptime) {
  const nk::Reading reading = bench.temperature->read();
  std::ostringstream line;
  line << "n=" << number << " up=" << uptime.count() << "s " << reading.metric << "=" << std::fixed
       << std::setprecision(1) << reading.value << reading.unit
       << " button=" << (bench.button->pressed() ? "down" : "up") << "\n";
  return line.str();
}

void send_text(int fd, std::string_view rest) {
  while (!rest.empty()) {
    const ssize_t sent = ::send(fd, rest.data(), rest.size(), 0);
    if (sent < 0) {
      if (errno == EINTR) continue;
      nk::throw_errno("send");
    }
    rest.remove_prefix(static_cast<std::size_t>(sent));
  }
}
```

`rest.remove_prefix(n)` lets the view begin `n` characters later. The text itself stays as it is. So the next `send` starts where the last one stopped, as with `subspan` in lesson 10.

And the new `run`:

```cpp
void run(nk::Bench& bench, const Target& target) {
  show(bench, false, true, false);
  const nk::UniqueFd fd = call(target);
  show(bench, false, false, true);
  std::cout << "connected" << std::endl;

  const auto start = std::chrono::steady_clock::now();
  for (int number = 1;; ++number) {
    const auto uptime = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - start);
    const std::string line = make_line(bench, number, uptime);
    send_text(fd.get(), line);
    std::cout << "sent: " << line << std::flush;
    std::this_thread::sleep_for(2s);
  }
}
```

**Run it.** Start `nc -l 9000` on the laptop, then `tempsend`. The lines appear on both sides. Breathe on the sensor, and the value climbs. Hold the button until the next line comes, and it says `button=down`. After the third line, press Ctrl-C on the **laptop**:

```text
pi@sentinel:~/bench $ NK_SIM=1 ./tempsend 192.168.1.23 9000
[yellow] ON
[yellow] off
[green] ON
connected
sent: n=1 up=0s temperature=21.0C button=up
sent: n=2 up=2s temperature=21.2C button=up
sent: n=3 up=4s temperature=21.4C button=up
sent: n=4 up=6s temperature=21.6C button=up
pi@sentinel:~/bench $ echo $?
141
```

**Why.** One more line was "sent", and then the program was gone, without a word. 141 is 128 + 13, and signal 13 is `SIGPIPE` (lesson 11). Red never came on, because a signal doesn't throw, and no `catch` sees it.

Now look at the breadboard. Expected on the Pi: red is dark, and **green may still be on.** Nobody has switched it off, and what a pin does without its program depends on the kernel version (module 03). If it is on, your device says "connected, all is well", and there is no program any more. This is the worst kind of failure: one that looks like success. If it is dark, the device says nothing at all. In neither case does it show the fault.

## Step 4: Survive the hang-up

**Goal.** The same event ends in a red LED. In `send_text`, give `send` the flag from lesson 11 in place of the `0`:

```cpp
    const ssize_t sent = ::send(fd, rest.data(), rest.size(), MSG_NOSIGNAL);
```

**Run it** the same way: start `nc -l 9000` on the laptop again, then `tempsend`, and press Ctrl-C on the laptop after the third line:

```text
pi@sentinel:~/bench $ NK_SIM=1 ./tempsend 192.168.1.23 9000
[yellow] ON
[yellow] off
[green] ON
connected
sent: n=1 up=0s temperature=21.0C button=up
sent: n=2 up=2s temperature=21.2C button=up
sent: n=3 up=4s temperature=21.4C button=up
sent: n=4 up=6s temperature=21.6C button=up
tempsend: send: Broken pipe
[red] ON
[green] off
[red] off
pi@sentinel:~/bench $ echo $?
1
```

**Why.** Now it is an ordinary error. `send` returns -1, `throw_errno` throws, and `main` shows red.

One thing is still not good. Line 4 went to nobody and looks like a success. The program noticed the hang-up only at the send after that, two to four seconds late in this run. On a slow network it can take longer (lesson 11).

## Step 5: Listen while you wait

**Goal.** Notice the hang-up at once, and let the laptop talk back.

Between two readings the program sleeps, and while it sleeps it is deaf. But you know a call that waits for two seconds *and* hears everything: `recv` with a time limit (lesson 8). It takes the place of the sleep. Add this above `run`:

```cpp
void limit_waiting(int fd, std::chrono::seconds limit) {
  timeval tv{};
  tv.tv_sec = limit.count();
  if (::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv) != 0) nk::throw_errno("SO_RCVTIMEO");
}

// Waits until something arrives, or until the socket's time limit is over.
// Returns false when the laptop has finished.
bool wait_for_reply(int fd) {
  nk::Bytes buffer(256);
  ssize_t received = ::recv(fd, buffer.data(), buffer.size(), 0);
  while (received < 0 && errno == EINTR) {   // only a knock at the door: go on waiting
    received = ::recv(fd, buffer.data(), buffer.size(), 0);
  }
  if (received == 0) return false;
  if (received > 0) {
    const auto count = static_cast<std::size_t>(received);
    std::cout << "got " << count << " bytes:\n" << nk::hexdump(nk::ByteView(buffer).first(count));
    return true;
  }
  if (errno == EAGAIN) return true;   // silence is fine: nobody has to answer
  nk::throw_errno("recv");
}
```

And three changes in `run`. Set the limit right after `call`:

```cpp
  limit_waiting(fd.get(), 2s);
```

Put this line in place of the sleep at the end of the loop:

```cpp
    if (!wait_for_reply(fd.get())) break;
```

And say goodbye behind the loop:

```cpp
  std::cout << "the laptop hung up" << std::endl;
```

**Run it.** Start `nc -l 9000` on the laptop again, and then `tempsend`. After the second line, type `hello` and Enter on the laptop. Four seconds later, press Ctrl-C there:

```text
pi@sentinel:~/bench $ NK_SIM=1 ./tempsend 192.168.1.23 9000
[yellow] ON
[yellow] off
[green] ON
connected
sent: n=1 up=0s temperature=21.0C button=up
sent: n=2 up=2s temperature=21.2C button=up
got 6 bytes:
0000  68 65 6c 6c 6f 0a                                 |hello.|
sent: n=3 up=3s temperature=21.4C button=up
sent: n=4 up=5s temperature=21.6C button=up
the laptop hung up
[green] off
pi@sentinel:~/bench $ echo $?
0
```

**Why.** Each result of `recv` has its own meaning here:

- `EAGAIN` is the normal case: two seconds of silence, and time for the next reading.
- `EINTR` is no silence. Somebody has only knocked (lesson 9), so the function goes on waiting, and no reading goes out early.
- Data ends the wait early, and the next reading goes out at once. Look at `up=`: the third one came with `hello`, and not two seconds after the second. The program reacts to each `recv` that brings something. It doesn't count lines. Two lines that arrive together bring one reading, and a line of 300 characters brings two, because the buffer has room for 256.
- 0 means that the laptop has finished. All LEDs go off at once, and red stays dark: hanging up is no fault. (If `nc` is ended before it has read everything, you get "Connection reset by peer" and a red LED. That is the second case of lesson 7.)

`wait_for_reply` shows the bytes as a hexdump, and doesn't compare them with a command. That is on purpose. Lesson 6 showed that one `recv` is not one message. Your Pi obeys its first commands in module 08, and there the lab gives you a finished function that reads one line. In module 09 you write such a function yourself.

## Step 6: Three experiments without new code

Start `nc -l 9000` on the laptop again whenever `tempsend` has ended.

1. **Pause the laptop.** While `tempsend` runs, press Ctrl-Z on the laptop. The Pi goes on: green stays on, and `sent:` keeps appearing. After five lines type `fg` on the laptop. They all arrive in one go. They were waiting in the laptop's kernel. (Windows has no Ctrl-Z like this. Use `nc` in a second SSH window, and the address `127.0.0.1`.)
2. **Type quickly.** Send two short lines from the laptop as fast as you can. Do you get two hexdumps or one? Both are right. And count the readings that follow: one for each hexdump, not one for each line.
3. **Ask the green LED a hard question.** In the first experiment it said "connected" while nobody was reading. What exactly does it promise?

It promises that nobody has hung up *as far as the Pi knows*. If somebody pulled the laptop's cable, green would stay on as well, for many minutes, because a cable says no goodbye (lesson 8). An honest LED needs a regular sign of life from the other side. That is a heartbeat, and you build it in module 14.

## What you built

A client that calls, reports, listens, and tells you on three LEDs when something goes wrong. It contains almost every call of this module.

It also contains all their traps, by hand: byte order, partial sends, `SIGPIPE`, the four results of `recv`. In the lab you put them into two headers, so that no later program has to think of them again. It starts in the course folder:

```sh
cd ~/course/code
```
