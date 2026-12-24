# The event loop: every descriptor brings its handler

**Where we are.** `epoll_echo` from lesson 2 works, but its loop must know everything: which descriptor is the door, which is a client. Each new kind of descriptor means another `if` in the middle of the program. Today you turn the loop into a class that knows nothing about its guests. Then you look at three ways in which such a class can go wrong.

## The switchboard operator

An operator at an old telephone switchboard does not know what you talk about. A lamp lights up, there is a label below it, and the operator plugs in the cable that the label names. When a new line arrives, it brings its own label.

That is our plan. Each descriptor is registered together with a **handler**, a function to call when it is ready. The loop does three things, over and over: wait, look up, call.

```text
          +-------------------------------+
          v                               |
   epoll_wait() ----> for each ready fd:  |
   (sleeps here)      find its handler    |
                      call it ------------+

   handlers:   fd 3 (button)   -> toggle the LED
               fd 0 (keyboard) -> read a line
               fd 5 (listener) -> accept a visitor
```

> **Key term — event loop:** a loop that waits for many descriptors at once and calls the handler that belongs to each one that is ready.

> **Key term — handler (callback):** a function you hand over now, to be called later by somebody else. In C++ that is usually a lambda, stored in a `std::function`, as in module 02.

> **Coming from C#:** This is close to an event with a delegate, and close to what `async`/`await` uses underneath. There are two differences. Nothing here runs in parallel, so handlers never need a lock against each other. And a lambda does not keep the things it captures by reference alive.

## See it in C++

`demos/mini_loop.cpp` holds a small loop and two very different guests:

```cpp
// A small event loop: every descriptor brings its own handler.
// The button switches the yellow LED. Type q and Enter to stop.
// In the simulation, Enter alone presses the fake button.
#include <sys/epoll.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstdint>
#include <functional>
#include <iostream>
#include <map>
#include <string_view>
#include <utility>

#include "nk/bench.hpp"
#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

class MiniLoop {
 public:
  using Handler = std::function<void(std::uint32_t events)>;

  MiniLoop() : epoll_(::epoll_create1(EPOLL_CLOEXEC)) {
    if (!epoll_) nk::throw_errno("epoll_create1");
  }

  void add(int fd, std::uint32_t events, Handler handler) {
    epoll_event wanted{};
    wanted.events = events;
    wanted.data.fd = fd;
    if (::epoll_ctl(epoll_.get(), EPOLL_CTL_ADD, fd, &wanted) < 0) nk::throw_errno("epoll_ctl");
    handlers_[fd] = std::move(handler);
  }

  void remove(int fd) {
    ::epoll_ctl(epoll_.get(), EPOLL_CTL_DEL, fd, nullptr);
    handlers_.erase(fd);
  }

  void run() {
    while (!stopping_) turn();
  }
  void stop() { stopping_ = true; }

 private:
  void turn() {
    std::array<epoll_event, 16> ready;
    const int count = ::epoll_wait(epoll_.get(), ready.data(), static_cast<int>(ready.size()), -1);
    if (count < 0) {
      if (errno == EINTR) return;
      nk::throw_errno("epoll_wait");
    }
    for (int i = 0; i < count; ++i) {
      const epoll_event& event = ready[static_cast<std::size_t>(i)];
      const auto found = handlers_.find(event.data.fd);
      if (found == handlers_.end()) continue;   // an earlier handler of this turn removed it
      const Handler handler = found->second;    // a copy: the handler may remove itself
      handler(event.events);
    }
  }

  nk::UniqueFd epoll_;
  std::map<int, Handler> handlers_;
  bool stopping_ = false;
};

int main() {
  try {
    nk::Bench bench = nk::open_bench();
    MiniLoop loop;
    int presses = 0;

    loop.add(bench.button->fd(), EPOLLIN, [&bench, &presses](std::uint32_t) {
      while (const auto event = bench.button->read_event()) {
        if (!event->pressed) continue;   // letting go is an event too
        bench.yellow->set(!bench.yellow->get());
        std::cout << "press " << ++presses << std::endl;
      }
    });

    constexpr int keyboard = 0;   // standard input is a descriptor like any other
    loop.add(keyboard, EPOLLIN, [&bench, &loop](std::uint32_t) {
      char text[64];
      const ssize_t got = ::read(keyboard, text, sizeof text);
      if (got < 0) nk::throw_errno("read keyboard");
      const std::string_view typed(text, static_cast<std::size_t>(got));
      if (got == 0 || typed.starts_with('q')) {
        std::cout << "stopping" << std::endl;
        return loop.stop();
      }
      if (bench.simulated) {
        auto& fake = static_cast<nk::FakeInput&>(*bench.button);   // safe: simulated says so
        fake.press();
        fake.release();
      }
    });

    std::cout << "waiting for the button and the keyboard" << std::endl;
    loop.run();
    bench.yellow->set(false);
  } catch (const std::exception& problem) {
    std::cerr << "mini_loop: " << problem.what() << "\n";
    return 1;
  }
}
```

- `std::map<int, Handler>` maps a descriptor number to a function. `turn()` has no `if` for buttons or keyboards.
- The button's handler reads *all* waiting events with a `while`. `read_event()` never waits. Module 03 built it that way for this day.
- Pressing and letting go are two events. We react to one of them.
- Standard input is descriptor 0. On a terminal, epoll can watch it like a socket.
- `stop()` only sets a flag. `run()` sees it when the current turn is over.
- `static_cast<nk::FakeInput&>` says: "I know that this `InputPin` is really a `FakeInput`". The compiler believes you, so ask `bench.simulated` first.

## Run it

On the Pi, with the breadboard from module 03:

```text
pi@sentinel:~/course/code $ ./build/m13/mini_loop
```

Press the button: the yellow LED changes, and `press 1` appears. Type `q` and Enter to stop. While the program waits for the button it also waits for the keyboard, in one thread. This is the same run in the simulation, where Enter alone presses the fake button:

```text
$ NK_SIM=1 ./build/m13/mini_loop
waiting for the button and the keyboard

[yellow] ON
press 1

[yellow] off
press 2
q
stopping
```

> **Common mistake:** Giving epoll a plain file. `./mini_loop < /dev/null` ends with `epoll_ctl: Operation not permitted`. A file on the SD card is always "ready", so waiting for it makes no sense, and epoll refuses it. Sockets, pipes, terminals, GPIO lines and timers are fine.

## Trap 1: the handler that removes itself

A handler for a client that has left wants to say `loop.remove(fd)`. But `remove()` erases the map entry, and in that entry lives the `std::function` that is *running at this moment*. The lambda's captured variables are destroyed under its feet. Whatever it does next with them reads freed memory.

`MiniLoop` makes a copy before the call, and runs the copy:

```cpp
const Handler handler = found->second;    // a copy: the handler may remove itself
handler(event.events);
```

That is correct, but it copies all captures for every single event. Lesson 4 gives you something better.

## Trap 2: the report about somebody who has left

`epoll_wait()` fills an array. That array is a photograph. While we work through it, the world moves on. Say descriptors 7 and 8 are both ready, and 7's handler decides to remove 8:

```text
 ready[] = { 7, 8 }          the photograph
 handle 7:  loop.remove(8)   8 has no handler any more
 handle 8:  ???
```

So the loop must look 8 up *when its turn comes*, and skip it if nobody is there. That is the `found == handlers_.end()` line. Without it, the program calls a function that does not exist.

## Trap 3: the number with a new owner

This one is nasty. The kernel always gives out the lowest free number. You know that from module 01. Now watch:

```text
 ready[] = { 7, 8 }
 handle 7:  remove(8), close 8
            accept a new visitor -> gets number 8 !
            add(8, handler of the NEW visitor)
 handle 8:  8 is in the map ... but the report was
            about the OLD 8
```

The lookup succeeds, and the new visitor's handler gets an event that never belonged to it. Perhaps it hears "hung up" about a client that has just arrived. Once in a thousand hours, under load, somebody is thrown out for no reason. You will not find this bug by testing.

Remember that `data` offers 64 bits of our choice. A descriptor needs only 32. So we count registrations, and write that count into the other half:

```text
 data.u64
 +--------------------------+--------------------------+
 | generation (upper 32)    | descriptor (lower 32)    |
 +--------------------------+--------------------------+

 old 8:  generation 12       report carries (12, 8)
 new 8:  generation 13       the entry says  13
                             12 != 13 -> skip
```

> **Key term — generation:** a counter that goes up with every registration. It tells apart two users of the same descriptor number.

Building such a key and taking it apart is module 04 work:

```cpp
const std::uint64_t key = std::uint64_t{generation} << 32 | static_cast<std::uint32_t>(fd);
const int fd_again = static_cast<int>(key & 0xFFFFFFFF);
const std::uint64_t generation_again = key >> 32;
```

`nk::EventLoop`, which you finish in the lab, handles all three traps. Its functions look like those of `MiniLoop`, plus `modify(fd, events)` to change what you wait for, and `run_once(timeout)` for a single turn. `run_once` returns `false` if nothing happened. That is made for tests: turn the loop by hand until it is quiet, then look at the result.

Two rules for using it:

- **Remove first, then close.** The other way round, the number may have a new owner before you get to `remove()`.
- **One thread.** Handlers run one after the other, so they need no mutex. The price is that no other thread may touch the loop, and that includes `stop()`.

> **On the bench:** Hold the button down and type `q` with the other hand. Then restart and press the button ten times as fast as you can. The count is right every time. Five milliseconds of debouncing in the kernel and a loop that never waits are enough.

## Check yourself

1. A handler calls `loop.remove()` for its *own* descriptor in the last line and then returns. Is trap 1 still a danger?

<details><summary>Answer</summary>If it is really the last thing, usually nothing visible happens. But the function object is still being destroyed while its own call is running, and the next person who adds a line below will not know. The loop should make it safe, not every handler.</details>

2. In trap 3, why is it not enough to compare the descriptor number?

<details><summary>Answer</summary>The number is the same: 8 and 8. Only the registration differs. That is why we need a second number that is never reused.</details>

3. Two handlers both change the same `int counter`. Do they need a mutex?

<details><summary>Answer</summary>No. The loop calls one after the other in one thread. There is no moment at which both run.</details>

## Recap

- An event loop maps descriptors to handlers. It waits, looks up and calls.
- Handlers may remove themselves and others, so the loop must keep a running handler alive and look every entry up afresh.
- A generation number in `epoll_event.data` exposes reports that are meant for a previous owner.

Trap 1 was about a function that disappears while it runs. The same thing can happen to a whole client object. The next lesson is about who keeps an object alive.
