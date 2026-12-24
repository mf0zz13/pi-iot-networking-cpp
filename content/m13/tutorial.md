# Tutorial: doorbell, one button and many listeners

You are going to build `doorbell`. Press the button on the breadboard, and everybody who is connected over the network reads `ding dong`. One thread and one epoll serve the button and all visitors.

We work close to the kernel here, without a loop class and without handlers. That way you see every part once. The lab then packs the same parts into classes.

You need the circuit from module 03 (button on GPIO23, green LED on GPIO22), two or three SSH windows and about 50 minutes. No `sudo`: your user is in the `gpio` group.

**Without the breadboard:** put `NK_SIM=1` in front of the command. Then Enter presses the button.

## Step 1: The button on the list

**Goal:** an epoll loop that waits for the button and nothing else.

```text
pi@sentinel:~ $ mkdir -p ~/bench && cd ~/bench
pi@sentinel:~/bench $ nano doorbell.cpp
```

```cpp
// A doorbell for the network. Press the button, and everybody who is connected hears it.
// Simulation (NK_SIM=1): Enter presses the button.
#include <sys/epoll.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstdint>
#include <iostream>
#include <string>

#include "nk/bench.hpp"
#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

constexpr int kKeyboard = 0;   // standard input

// operation: EPOLL_CTL_ADD for a new descriptor, EPOLL_CTL_MOD to change what we wait for.
void watch(int epoll, int operation, int fd, std::uint32_t events) {
  epoll_event wanted{};
  wanted.events = events;
  wanted.data.fd = fd;
  if (::epoll_ctl(epoll, operation, fd, &wanted) < 0) nk::throw_errno("epoll_ctl");
}

class Doorbell {
 public:
  explicit Doorbell(nk::Bench& bench) : bench_(bench), epoll_(::epoll_create1(EPOLL_CLOEXEC)) {
    if (!epoll_) nk::throw_errno("epoll_create1");
    watch(epoll_.get(), EPOLL_CTL_ADD, bench_.button->fd(), EPOLLIN);
    if (bench_.simulated) watch(epoll_.get(), EPOLL_CTL_ADD, kKeyboard, EPOLLIN);
  }

  void run() {
    while (true) {
      std::array<epoll_event, 16> ready;
      const int count = ::epoll_wait(epoll_.get(), ready.data(), static_cast<int>(ready.size()), -1);
      if (count < 0) {
        if (errno == EINTR) continue;
        nk::throw_errno("epoll_wait");
      }
      for (int i = 0; i < count; ++i) {
        const epoll_event& event = ready[static_cast<std::size_t>(i)];
        const int fd = event.data.fd;
        if (fd == bench_.button->fd()) {
          on_button();
        } else if (bench_.simulated && fd == kKeyboard) {
          on_keyboard();
        }
      }
    }
  }

 private:
  void on_button() {
    while (const auto event = bench_.button->read_event()) {
      if (!event->pressed) continue;
      ++rings_;
      std::cout << "ring " << rings_ << std::endl;
    }
  }

  void on_keyboard() {
    char text[64];
    if (::read(kKeyboard, text, sizeof text) <= 0) {   // Ctrl-D: no more presses
      ::epoll_ctl(epoll_.get(), EPOLL_CTL_DEL, kKeyboard, nullptr);
      return;
    }
    auto& fake = static_cast<nk::FakeInput&>(*bench_.button);
    fake.press();
    fake.release();
  }

  nk::Bench& bench_;
  nk::UniqueFd epoll_;
  int rings_ = 0;
};

int main() {
  try {
    nk::Bench bench = nk::open_bench();
    Doorbell bell(bench);
    std::cout << "doorbell ready" << std::endl;
    bell.run();
  } catch (const std::exception& problem) {
    std::cerr << "doorbell: " << problem.what() << "\n";
    return 1;
  }
}
```

**Run it:**

```text
$ g++ -std=c++20 -Wall -Wextra -Wpedantic -g -I ~/course/code/netkit/include \
    doorbell.cpp -o doorbell
$ ./doorbell
doorbell ready
ring 1
ring 2
```

**What you should see.** One line per press, and nothing when you let go. Ctrl-C ends the program.

**Why.** For one descriptor, `poll()` would do. But look at the simulation: there the keyboard is a *second* descriptor in the same loop, and it cost one more `watch()` and one more `else if`. The network will be the third.

`on_button()` empties the button's event store with a `while`. `on_keyboard()` takes descriptor 0 off the list when the input ends. A closed input is "ready to read" for ever, so without that line the loop would spin.

## Step 2: Open the door

**Goal:** visitors can connect, and the green LED shows that somebody is listening.

Add these includes:

```cpp
#include <fcntl.h>
#include <sys/socket.h>
#include <map>
#include <system_error>
#include <utility>
#include "nk/tcp_server.hpp"
```

Below `kKeyboard`, add:

```cpp
constexpr std::size_t kMaxVisitors = 100;

struct Visitor {
  nk::UniqueFd fd;
};

void do_not_wait(int fd) {
  const int flags = ::fcntl(fd, F_GETFL);
  if (flags < 0 || ::fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) nk::throw_errno("fcntl");
}
```

The class gets a listener. Replace the constructor:

```cpp
  Doorbell(nk::Bench& bench, nk::UniqueFd listener)
      : bench_(bench), listener_(std::move(listener)), epoll_(::epoll_create1(EPOLL_CLOEXEC)) {
    if (!epoll_) nk::throw_errno("epoll_create1");
    do_not_wait(listener_.get());
    watch(epoll_.get(), EPOLL_CTL_ADD, listener_.get(), EPOLLIN);
    watch(epoll_.get(), EPOLL_CTL_ADD, bench_.button->fd(), EPOLLIN);
    if (bench_.simulated) watch(epoll_.get(), EPOLL_CTL_ADD, kKeyboard, EPOLLIN);
  }
```

Replace the members at the end of the class. The order matters, because it is the order in which they are initialised:

```cpp
  nk::Bench& bench_;
  nk::UniqueFd listener_;
  nk::UniqueFd epoll_;
  std::map<int, Visitor> visitors_;
  int rings_ = 0;
```

In `run()`, put a new branch after the one for the button:

```cpp
        } else if (fd == listener_.get()) {
          on_visitor();
```

Add the function next to `on_button()`:

```cpp
  void on_visitor() {
    try {
      nk::Accepted visitor = nk::tcp_accept(listener_.get());
      if (visitors_.size() == kMaxVisitors) return;   // `visitor` closes itself: we are full
      const int number = visitor.fd.get();
      do_not_wait(number);
      watch(epoll_.get(), EPOLL_CTL_ADD, number, EPOLLIN);
      visitors_.emplace(number, Visitor{std::move(visitor.fd)});
      std::cout << "+ " << visitor.peer.to_string() << ", listening: " << visitors_.size() << std::endl;
      bench_.green->set(true);
    } catch (const std::system_error& problem) {
      if (problem.code().value() != EAGAIN) throw;   // EAGAIN: the visitor left before we looked
    }
  }
```

In `on_button()`, let the output say how many people hear it:

```cpp
      std::cout << "ring " << rings_ << " for " << visitors_.size() << std::endl;
```

And replace `main`:

```cpp
int main(int argc, char** argv) {
  try {
    const std::string bind_address = argc > 1 ? argv[1] : "127.0.0.1";
    const auto port = static_cast<std::uint16_t>(argc > 2 ? std::stoi(argv[2]) : 5131);
    nk::Bench bench = nk::open_bench();
    Doorbell bell(bench, nk::tcp_listen(port, bind_address));
    std::cout << "doorbell on " << bind_address << ":" << port << std::endl;
    bell.run();
  } catch (const std::exception& problem) {
    std::cerr << "doorbell: " << problem.what() << "\n";
    return 1;
  }
}
```

**Run it.** Compile as before and start `./doorbell`. In a second window run `nc 127.0.0.1 5131`, and press the button:

```text
doorbell on 127.0.0.1:5131
+ 127.0.0.1:52944, listening: 1
ring 1 for 1
```

The green LED is on. **Now press Ctrl-C in the `nc` window, and run `top`.** Expected on the Pi: `doorbell` at the top of the list, at nearly 100 %.

**Why.** The visitor hung up. That makes the descriptor ready to read, and our loop has no branch for it. epoll is level-triggered, so it reports the same thing again, and again. You have built the endless loop from lesson 2, question 2. Remember how it looks. Press Ctrl-C.

## Step 3: Notice who leaves

**Goal:** a visitor who hangs up is removed, and the LED goes out with the last one.

Above the class:

```cpp
// Visitors have nothing to say to a doorbell. We read only to notice that they leave.
bool still_there(int fd) {
  std::array<char, 1024> ignored;
  const ssize_t got = ::read(fd, ignored.data(), ignored.size());
  if (got < 0) return errno == EAGAIN || errno == EINTR;
  return got > 0;
}
```

At the end of the chain in `run()`, after the keyboard:

```cpp
        } else {
          on_client(fd);
        }
```

And two more private functions:

```cpp
  void on_client(int fd) {
    if (!still_there(fd)) drop(fd, "left");
  }

  void drop(int fd, const char* reason) {
    visitors_.erase(fd);   // closes the socket, and that takes it off the epoll list
    std::cout << "- visitor " << fd << " " << reason << ", listening: " << visitors_.size() << std::endl;
    if (visitors_.empty()) bench_.green->set(false);
  }
```

**Run it** with a visitor who connects, hears one ring and leaves. In the simulation:

```text
doorbell on 127.0.0.1:5131
+ 127.0.0.1:40294, listening: 1
[green] ON
ring 1 for 1
- visitor 7 left, listening: 0
[green] off
```

`top` shows 0 % now.

**Why.** `still_there()` is the table from lesson 1, reduced to yes or no. "Nothing now" and "interrupted" mean yes. Zero and every other error mean no. We read what a visitor types and throw it away. If we ignored it, the descriptor would stay ready and the loop would spin again.

## Step 4: Ring for everybody

**Goal:** every visitor gets the text, and a slow one delays nobody.

Add `#include <iterator>`, and next to the other constants:

```cpp
constexpr std::size_t kMaxWaiting = 64 * 1024;      // bytes per visitor
```

A visitor gets an output buffer:

```cpp
struct Visitor {
  nk::UniqueFd fd;
  std::string waiting;   // text the kernel has not taken yet
};
```

In `on_visitor()`, the new visitor starts with an empty one: `Visitor{std::move(visitor.fd), ""}`.

Above `still_there()`, the heart of the program:

```cpp
// Hands over as much as the kernel takes. Returns false when this visitor must go.
bool flush(Visitor& visitor) {
  if (!visitor.waiting.empty()) {
    const ssize_t taken =
        ::send(visitor.fd.get(), visitor.waiting.data(), visitor.waiting.size(), MSG_NOSIGNAL);
    if (taken < 0 && errno != EAGAIN && errno != EINTR) return false;
    if (taken > 0) visitor.waiting.erase(0, static_cast<std::size_t>(taken));
  }
  if (visitor.waiting.size() > kMaxWaiting) return false;   // this one does not listen
  return true;
}
```

In `on_button()`, after the output line, add `ring("ding dong " + std::to_string(rings_) + "\n");`. The function itself:

```cpp
  void ring(const std::string& text) {
    for (auto it = visitors_.begin(); it != visitors_.end();) {
      const auto next = std::next(it);   // drop() may erase the entry we stand on
      it->second.waiting += text;
      if (!flush(it->second)) drop(it->first, "does not keep up");
      it = next;
    }
  }
```

**Run it** with two visitors in two windows. Press twice. Both see:

```text
ding dong 1
ding dong 2
```

**Why.** `ring()` only ever adds to the back of `waiting`, and `flush()` only ever takes from the front. So the order is right without a special case.

Look at the loop in `ring()`. `drop()` erases an entry from the map we are walking over. That would leave `it` pointing at nothing, so we fetch `next` *before*: `std::next(it)` is the position after `it`. It works, because this one loop knows about it. `nk::Connection` solves the problem once for all callers: it never closes inside `send()`.

One thing is still missing. If the kernel leaves something over, it lies in `waiting` until the *next* ring. On a quiet evening that can take hours.

## Step 5: Send the rest when there is room

**Goal:** what is left over goes out as soon as the visitor makes room, without a new ring.

Now epoll has to tell us about room. `flush()` knows whether anything is waiting, so it is the right place to ask. It needs the epoll descriptor for that. Replace the first line and the end of the function:

```cpp
bool flush(int epoll, Visitor& visitor) {
```

```cpp
  if (visitor.waiting.size() > kMaxWaiting) return false;   // this one does not listen
  std::uint32_t events = EPOLLIN;
  if (!visitor.waiting.empty()) events |= EPOLLOUT;
  watch(epoll, EPOLL_CTL_MOD, visitor.fd.get(), events);
  return true;
}
```

In `ring()`, pass it on: `flush(epoll_.get(), it->second)`.

`on_client()` was called for one reason so far. Now there are two, and it must know which. In `run()` write `on_client(fd, event.events);`, and replace the function:

```cpp
  void on_client(int fd, std::uint32_t events) {
    const auto found = visitors_.find(fd);
    if (found == visitors_.end()) return;   // dropped earlier in this turn
    if ((events & ~static_cast<std::uint32_t>(EPOLLOUT)) != 0 && !still_there(fd)) {
      drop(fd, "left");
    } else if ((events & EPOLLOUT) != 0 && !flush(epoll_.get(), found->second)) {
      drop(fd, "broke");
    }
  }
```

**Run it** as in step 4. With two attentive visitors you see the same output as before, and `top` still shows 0 %. That second part is worth checking: if `EPOLLOUT` stayed on, you would find a busy core here. The new lines go to work when somebody falls behind, and step 6 makes that happen.

**Why.** The three new lines in `flush()` are rules 2 and 5 from lesson 5 in one place: ask for room while something is waiting, and stop asking when nothing is.

The expression `events & ~EPOLLOUT` means "any bit except EPOLLOUT". It covers `EPOLLIN`, `EPOLLHUP` and `EPOLLERR`. In all three cases a `read()` finds out what is going on.

## Step 6: On the bench, with a sleeping visitor

**Goal:** prove that one bad visitor does not stop the bell.

Keep two visitors connected, one of them from your laptop. The safe way is the tunnel from module 08: run `ssh -L 5131:127.0.0.1:5131 pi@sentinel.local` on the laptop, and `nc 127.0.0.1 5131` in a second laptop window.

In the *other* visitor's window press **Ctrl-Z**. That freezes `nc`: it is still connected, but it reads nothing. Now press the button a few times. The laptop hears every ring at once. Type `fg` in the frozen window, and `nc` wakes up: all the missed rings appear together. The kernel had kept them.

Module 08's server would have stood still as soon as the buffer of the frozen client was full.

How long does the patience last? Your finger cannot press often enough to find out, but the simulation can. `yes ""` presses Enter without a pause. This run had one healthy and one frozen visitor:

```text
$ (sleep 20; yes "") | NK_SIM=1 ./doorbell 2> /dev/null > bell.log
$ grep -v ring bell.log
doorbell on 127.0.0.1:5131
+ 127.0.0.1:45684, listening: 1
+ 127.0.0.1:45696, listening: 2
- visitor 8 does not keep up, listening: 1
```

The 20 seconds are for connecting and pressing Ctrl-Z. End it with Ctrl-C. In this run the frozen visitor was dropped after 76,882 rings. First the kernel's buffers had to fill, then our 64 KiB. The healthy visitor got every single ring.

> **Pi 4B limit:** 100 visitors with at most 64 KiB each are 6.4 MB. The two constants at the top of the file are a memory budget. Without them, a few frozen laptops could use up the memory of a small Pi in the weeks between two restarts.

> **Safety:** With `./doorbell 0.0.0.0` everybody in your network can listen. A doorbell gives away when you are at home. Use the tunnel, or your own network only, and never forward the port in the router.

## Step 7: Look at it from outside

**Goal:** see that there is one thread, and that it sleeps.

```text
$ ps -o nlwp,time,cmd -C doorbell
NLWP     TIME CMD
   1 00:00:00 ./doorbell
$ strace -p $(pgrep -x doorbell) -e trace=epoll_wait,epoll_pwait,read,sendto
```

(`strace -p` attaches to a running program. If it answers "Operation not permitted", put `sudo` in front.) Press the button once. Here is what a press looks like, from a run in the simulation:

```text
epoll_wait(6, [{events=EPOLLIN, data={u32=3, u64=3}}], 16, -1) = 1
read(3, "\1\0\0\0\0\0\0\0\241/c{\262\0\0\0", 16) = 16
sendto(7, "ding dong 1\n", 12, MSG_NOSIGNAL, NULL, 0) = 12
read(3, "\0\0\0\0\0\0\0\0VNc{\262\0\0\0", 16) = 16
```

The kernel reports descriptor 3, the button. The program reads the press, sends the text to descriptor 7, and reads the release. Then it goes back into `epoll_wait` and sleeps. On an ARM processor the call may appear as `epoll_pwait`, and a real GPIO event is 48 bytes long.

## What you built

A device: one physical input, any number of network listeners, one thread, a fixed memory budget. The finished program is in `~/course/code/m13-epoll/tutorial/doorbell.cpp`.

You also felt where it creaks. `run()` knows everybody by name. The rule "do not erase while you walk" lives in one loop, and the next loop will forget it. And visitors cannot *do* anything yet. The lab fixes all three.
