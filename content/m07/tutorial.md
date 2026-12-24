# Guided build: the Pi reports its temperature to your laptop

You build `tempsend`, a program that reads the sensor every two seconds and sends the value to your laptop over TCP. The three LEDs tell the story of the connection:

| LED | Meaning |
|---|---|
| yellow | connecting |
| green | connected, all is well |
| red | something broke |

These are the same meanings as in every later module, up to the finished device.

We make two decisions before the first line of code.

**The Pi is the client, the laptop is the server.** The laptop runs `nc -l`, which is a complete server for our purposes. The Pi calls. This is also how real IoT devices work: they call out, and nobody has to be able to call in.

**The line contains no clock time.** A line will look like this: `n=1 up=0s temperature=21.4C button=up`. The part `up=` is seconds since the program started.

> **Pi 4B limit:** The Pi has no battery-backed clock. After a power cut its date is wrong until it has asked a time server. A wrong timestamp is worse than none, because it looks right. So we send the uptime from `steady_clock`, which only counts forward, and the receiver can add its own clock time.

## What you need

- The breadboard as you left it in module 05. No wiring changes.
- Your laptop on the same network as the Pi, with `nc`. macOS and Linux have it, or offer it as a package. On Windows, install Nmap and use its `ncat -l 5050`.
- The laptop's IPv4 address. On the laptop: `ip -4 addr` (Linux), `ipconfig getifaddr en0` (macOS) or `ipconfig` (Windows). A shortcut on the Pi: `echo $SSH_CLIENT` prints the address you logged in from, if that connection uses IPv4.

We use port 5050 here, because macOS uses 5000 for itself. If the laptop asks whether `nc` may accept connections, allow it for your private network.

No laptop at hand? Run `nc -l 5050` in a second SSH session on the Pi and use the address `127.0.0.1`.

> **On the bench:** Your user `pi` belongs to the groups `gpio` and `i2c`, so nothing here needs `sudo`. Stop other programs that use the LEDs. Only one program at a time can own a pin.

Without a breadboard, put `NK_SIM=1` in front of the command. The LEDs then appear as text, such as `[yellow] ON`. The outputs below come from such a run. On the real board the lines in square brackets are missing, because you have the real LEDs, and your temperatures are different.

Create the file `~/tempsend.cpp`. Build and start it like this in every step, with your laptop's address in place of 192.168.1.20:

```text
pi@sentinel:~ $ cd ~/course/code
pi@sentinel:~/course/code $ g++ -std=c++20 -Wall -Wextra -Inetkit/include ~/tempsend.cpp -o /tmp/tempsend
pi@sentinel:~/course/code $ /tmp/tempsend 192.168.1.20 5050
```

## Step 1: arguments, LEDs, and a place for errors

**Goal:** a frame that checks its input and shows every error on the red LED.

**Code.** The file starts with the includes and a function that refuses bad input:

```cpp
// Sends the temperature to a listening laptop over TCP, and shows the state on the LEDs.
//   tempsend IP PORT           first, on the laptop: nc -l 5050
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>

#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <thread>

#include "nk/bench.hpp"
#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/ipv4.hpp"
#include "nk/unique_fd.hpp"

struct Target {
  nk::Ipv4Addr ip;
  std::uint16_t port;
};

std::optional<Target> parse_target(int argc, char** argv) {
  if (argc != 3) return std::nullopt;
  const auto ip = nk::Ipv4Addr::parse(argv[1]);
  const int port = std::atoi(argv[2]);  // gives 0 if the text is not a number
  if (!ip || port < 1 || port > 65535) return std::nullopt;
  return Target{*ip, static_cast<std::uint16_t>(port)};
}
```

`Ipv4Addr::parse` is your work from module 06. It accepts only complete, correct addresses. So this program takes numbers, not names. That keeps the tutorial short. In the lab you write the version that handles names.

Below it goes the function that will grow, and the frame around it:

```cpp
void run(nk::Bench& bench, const Target& target) {
  bench.yellow->set(true);
  std::cout << "would call " << target.ip.to_string() << " port " << target.port << "\n";
  std::this_thread::sleep_for(std::chrono::seconds(1));
}

int run_and_show_errors(nk::Bench& bench, const Target& target) {
  try {
    run(bench, target);
    return 0;
  } catch (const std::exception& problem) {
    std::cerr << problem.what() << "\n";
    bench.yellow->set(false);
    bench.green->set(false);
    bench.red->set(true);
    std::this_thread::sleep_for(std::chrono::seconds(3));  // time to see the red LED
    return 1;
  }
}

int main(int argc, char** argv) {
  const auto target = parse_target(argc, argv);
  if (!target) {
    std::cerr << "usage: tempsend IP PORT\n";
    return 2;
  }
  try {
    nk::Bench bench = nk::open_bench();
    return run_and_show_errors(bench, *target);
  } catch (const std::exception& problem) {
    std::cerr << "breadboard: " << problem.what() << "\n";
    return 1;
  }
}
```

**Run it** without arguments, then with your laptop's address:

```text
usage: tempsend IP PORT
```

```text
[yellow] ON
would call 192.168.1.20 port 5050
```

**Why:** `run` may throw from anywhere. There is one place that turns an exception into a red LED, and nothing else in the program has to think about it. The three seconds of sleep are for you: when the program ends, it gives up the pins, and the LED may go off before you have looked.

## Step 2: call the laptop

**Goal:** yellow while connecting, green when connected, red when refused.

**Code.** Add `call` above `run`:

```cpp
nk::UniqueFd call(const Target& target) {
  sockaddr_in peer{};
  peer.sin_family = AF_INET;
  peer.sin_port = htons(target.port);
  peer.sin_addr.s_addr = htonl(target.ip.value);

  nk::UniqueFd fd(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!fd) nk::throw_errno("socket");
  if (::connect(fd.get(), reinterpret_cast<const sockaddr*>(&peer), sizeof peer) != 0) {
    nk::throw_errno("connect to " + target.ip.to_string());
  }
  return fd;
}
```

And replace `run`:

```cpp
void run(nk::Bench& bench, const Target& target) {
  bench.yellow->set(true);
  const nk::UniqueFd fd = call(target);
  bench.yellow->set(false);
  bench.green->set(true);
  std::cout << "connected\n";
  std::this_thread::sleep_for(std::chrono::seconds(3));
}
```

**Run it** first without `nc` on the laptop:

```text
[yellow] ON
connect to 192.168.1.20: Connection refused
[yellow] off
[red] ON
```

Then start `nc -l 5050` on the laptop and run it again:

```text
[yellow] ON
[yellow] off
[green] ON
connected
```

**What you should see:** yellow only flashes, because a local connection is ready in milliseconds. If yellow stays on for about three seconds and then red comes with "No route to host", the address is wrong or the laptop is asleep. If yellow stays on much longer, the laptop's firewall is probably dropping the call silently. Press Ctrl-C and check, or wait about two minutes for "Connection timed out".

**Why:** this is lesson 1, using `Ipv4Addr`. `call` returns a `UniqueFd` by value. The connection moves out to `run`, which then owns it. If `connect` throws, the half-finished socket is closed on the way out.

## Step 3: send readings, and lose the program

**Goal:** one line every two seconds. We also build in the mistake from lesson 5 on purpose, to see it on real LEDs.

**Code.** Two functions above `run`:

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

void send_text(int fd, const std::string& text) {
  std::size_t done = 0;  // how many bytes the kernel has accepted so far
  while (done < text.size()) {
    const ssize_t sent = ::send(fd, text.data() + done, text.size() - done, 0);
    if (sent < 0) {
      if (errno == EINTR) continue;
      nk::throw_errno("send");
    }
    done += static_cast<std::size_t>(sent);
  }
}
```

And the new `run`:

```cpp
void run(nk::Bench& bench, const Target& target) {
  using Clock = std::chrono::steady_clock;
  const auto start = Clock::now();

  bench.yellow->set(true);
  const nk::UniqueFd fd = call(target);
  bench.yellow->set(false);
  bench.green->set(true);
  std::cout << "connected" << std::endl;

  for (int number = 1;; ++number) {
    const auto uptime = std::chrono::duration_cast<std::chrono::seconds>(Clock::now() - start);
    const std::string line = make_line(bench, number, uptime);
    send_text(fd.get(), line);
    std::cout << "sent: " << line << std::flush;
    std::this_thread::sleep_for(std::chrono::seconds(2));
  }
}
```

**Run it.** On the laptop, start `nc -l 5050`, then start `tempsend`:

```text
[yellow] ON
[yellow] off
[green] ON
connected
sent: n=1 up=0s temperature=21.0C button=up
sent: n=2 up=2s temperature=21.2C button=up
sent: n=3 up=4s temperature=21.4C button=up
```

The laptop shows the same lines. Breathe on the sensor and watch the value climb. Hold the button until the next line comes, and it says `button=down`.

Now press Ctrl-C on the **laptop**. One more line is "sent", and then:

```text
sent: n=4 up=6s temperature=21.6C button=up
pi@sentinel:~/course/code $ echo $?
141
```

**What you should see:** the red LED never came on. The program that was supposed to report the error is dead.

**Why:** 141 is 128 + 13, and signal 13 is `SIGPIPE`. The line with the red LED is in a `catch` block, and a signal does not throw.

> **Common mistake:** "I catch every exception in `main`, so I am safe." Some ways to die are not exceptions. This one has its own switch, and you have to know it.

## Step 4: survive the hang-up

**Goal:** the same event ends in a red LED.

**Code.** In `send_text`, replace the last argument of `send`, the `0`, with `MSG_NOSIGNAL`:

```cpp
void send_text(int fd, const std::string& text) {
  std::size_t done = 0;  // how many bytes the kernel has accepted so far
  while (done < text.size()) {
    const ssize_t sent = ::send(fd, text.data() + done, text.size() - done, MSG_NOSIGNAL);
    if (sent < 0) {
      if (errno == EINTR) continue;
      nk::throw_errno("send");
    }
    done += static_cast<std::size_t>(sent);
  }
}
```

**Run it** the same way, and press Ctrl-C on the laptop after the third line:

```text
sent: n=3 up=4s temperature=21.4C button=up
sent: n=4 up=6s temperature=21.6C button=up
send: Broken pipe
[green] off
[red] ON
```

**What you should see:** green goes off, red comes on for three seconds, and the exit code is 1.

**Why:** the error is now an ordinary one: `send` returns -1, `throw_errno` throws, `run_and_show_errors` catches. Line 4 still looks like a success, though it went to nobody. We notice the hang-up only at the send after that, up to four seconds late.

## Step 5: listen while you wait

**Goal:** notice the hang-up at once, and let the laptop talk back.

The program sleeps two seconds between readings. While it sleeps, it is deaf. But we know a call that waits for up to two seconds *and* hears everything: `recv` with a timeout. So we replace the sleep by a `recv`.

**Code.** Add above `run`:

```cpp
// Waits until something arrives or the socket's time limit is over.
// Returns false when the laptop has ended the conversation.
bool wait_for_reply(int fd) {
  nk::Bytes buffer(256);
  const ssize_t received = ::recv(fd, buffer.data(), buffer.size(), 0);
  if (received == 0) return false;
  if (received > 0) {
    const auto count = static_cast<std::size_t>(received);
    std::cout << "got " << count << " bytes:\n" << nk::hexdump(nk::ByteView(buffer).first(count));
    return true;
  }
  if (errno == EAGAIN || errno == EINTR) return true;  // silence is fine: nobody has to answer
  nk::throw_errno("recv");
}
```

And the final `run`. New are the `setsockopt`, the `wait_for_reply` in place of the sleep, and the friendly ending:

```cpp
void run(nk::Bench& bench, const Target& target) {
  using Clock = std::chrono::steady_clock;
  const auto start = Clock::now();

  bench.yellow->set(true);
  const nk::UniqueFd fd = call(target);
  bench.yellow->set(false);
  bench.green->set(true);
  std::cout << "connected" << std::endl;

  const timeval two_seconds{2, 0};
  if (::setsockopt(fd.get(), SOL_SOCKET, SO_RCVTIMEO, &two_seconds, sizeof two_seconds) != 0) {
    nk::throw_errno("setsockopt");
  }

  for (int number = 1;; ++number) {
    const auto uptime = std::chrono::duration_cast<std::chrono::seconds>(Clock::now() - start);
    const std::string line = make_line(bench, number, uptime);
    send_text(fd.get(), line);
    std::cout << "sent: " << line << std::flush;
    if (!wait_for_reply(fd.get())) break;
  }
  bench.green->set(false);
  std::cout << "the laptop hung up\n";
}
```

**Run it.** After the second line, type `hello` and Enter on the laptop. Later, press Ctrl-C there:

```text
sent: n=1 up=0s temperature=21.0C button=up
sent: n=2 up=2s temperature=21.2C button=up
got 6 bytes:
0000  68 65 6c 6c 6f 0a                                 |hello.|
sent: n=3 up=2s temperature=21.4C button=up
sent: n=4 up=5s temperature=21.6C button=up
[green] off
the laptop hung up
```

**What you should see:** after `hello` the next reading comes at once. Look at `up=2s` twice. And after Ctrl-C the green LED goes off immediately, not seconds later.

**Why:** three results, three meanings.

- `EAGAIN` is the normal case. Two seconds of silence, time for the next reading.
- Data ends the wait early, so any key press followed by Enter asks for a fresh reading.
- 0 means that the laptop has finished. That is not a fault, so red stays off. If the laptop cuts the connection off without a goodbye, `recv` reports "Connection reset by peer" instead, and that does turn red on.

`wait_for_reply` prints the bytes as a hexdump and does not compare them with a command. That is a decision, not laziness. After lesson 3 you know that one `recv` is not one message. Commands have to wait until module 09, when you can find their edges.

## Step 6: three experiments, no new code

1. **Pause the laptop.** While `tempsend` runs, press Ctrl-Z on the laptop. `nc` is frozen. The Pi goes on: green stays on, and "sent" lines keep appearing. Wait for five of them, then type `fg` on the laptop. All five arrive in one go. They were waiting in the receive buffer of the laptop's kernel. (On Windows, do this with `nc` in a second SSH session on the Pi.)
2. **Type quickly.** Type a line and Enter, twice, as fast as you can. Usually you get two hexdumps. Now and then both lines are in one. You have seen both results in lesson 3.
3. **Ask the green LED a hard question.** In the first experiment the LED said "all is well" while nobody was reading. What exactly does green promise?

Answer to the third: green means that the connection was fine the last time the kernel heard something. It does not mean that the readings are being used. If somebody cut the laptop's cable, green would also stay on, for many minutes. Making the LED honest takes heartbeats, which are part of module 14.

## The finished program

It is in `m07-tcp-clients/tutorial/tempsend.cpp`. Compare it with yours.

You have now used almost every call that the lab needs, in a program that does everything itself. Only names are missing, and those you met in lesson 2. In the lab you turn those calls into a small library, so that no later program has to think about byte order, partial sends or `SIGPIPE` again.
