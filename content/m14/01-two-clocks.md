# Two clocks, and a timer that is a descriptor

**Where we are.** Your event loop from module 13 serves a button and any number of clients in one thread. But it only wakes up when somebody else does something. A laptop whose battery dies does nothing, so nothing happens in your program either. To notice that, the loop needs a clock of its own.

## The kitchen timer

There are two ways to boil an egg. You can stand in front of the kitchen clock and look at it again and again. Or you can wind up a kitchen timer, do something else, and let it ring.

The loop already has a way to wait for things that ring: descriptors. So Linux offers a timer that *is* a descriptor.

> **Key term — timerfd:** a timer that you reach through a file descriptor. When the time is up, the descriptor becomes readable. `poll` and `epoll` can wait for it like for a socket or a button.

No thread, no `sleep`, no new kind of waiting. One more descriptor in the same loop.

## Which clock?

Module 02 named two clocks. Now the difference decides whether your device works.

| | Wall clock | Monotonic clock |
|---|---|---|
| Answers | "What time is it?" | "How much time has passed?" |
| In C++ | `system_clock` | `steady_clock` |
| For Linux calls | `CLOCK_REALTIME` | `CLOCK_MONOTONIC` |
| Can jump | yes, in both directions | no, it only moves forward |
| Use it for | dates in logs and readings | timeouts, delays, intervals |

> **Key term — monotonic clock:** a clock that never goes back and never jumps. Its zero point is roughly the moment of booting, so its value means nothing as a date. Only differences count.

> **Pi 4B limit:** The Pi 4B has no battery for a clock. After power-up, Linux starts from the last time it saved on the card. If the Pi was unplugged for a week, its date is a week behind. A few seconds after the network is up, a time server (NTP) corrects it, and the wall clock jumps by a week. A "try again in 5 seconds" that is measured with the wall clock fires far too early. After a jump backwards it may not fire for a very long time. That is why every timer in this course uses `CLOCK_MONOTONIC`.

## How a timerfd works

There are three calls:

```text
 timerfd_create(clock, flags)        -> a descriptor
 timerfd_settime(fd, 0, &setting, …) -> wind it up
 read(fd, &count, 8)                 -> how often did it ring?
```

The setting is an `itimerspec` with two times in it:

| Field | Meaning | If it is zero |
|---|---|---|
| `it_value` | time until the first ring | the timer is **switched off** |
| `it_interval` | time between later rings | it rings only once |

Each time is a `timespec`: whole seconds in `tv_sec`, and the rest in `tv_nsec`, in **nanoseconds**. One millisecond is 1,000,000 of them. So 2,500 ms is 2 seconds and 500,000,000 nanoseconds.

The first row has a trap. "Start in 0 milliseconds" sounds like "at once". For the kernel it means "off". Whoever wants "at once" must ask for a tiny time, such as 1 nanosecond. A negative time is refused with `EINVAL`.

`read` returns exactly 8 bytes: a `std::uint64_t` with the number of rings since the last `read`. Usually that is 1. If your program was busy for a while, it is more. The timer does not queue up old rings one by one; it tells you the total. Winding the timer up again, or switching it off, throws away the rings that nobody has read. A `read` after that finds nothing and says `EAGAIN`, until the new time is up.

Reading also makes the descriptor quiet again. Your loop is level-triggered, so an unread timer is reported on every turn. If you forget the `read`, one core of the Pi runs at 100 %.

> **Common mistake:** Treating a timer handler as "nothing to read here, only a signal to do something". Read the 8 bytes first, every time, and then do the work.

## See it in C++

`demos/ticker.cpp` rings once a second and shows both clocks. After the third ring it is busy for 2.5 seconds, on purpose.

```cpp
// A timer in the event loop. It compares two clocks, and it is late on purpose once.
//   ticker [SECONDS]
#include <sys/timerfd.h>
#include <unistd.h>

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <thread>

#include "nk/error.hpp"
#include "nk/event_loop.hpp"
#include "nk/unique_fd.hpp"

int main(int argc, char** argv) {
  using std::chrono::steady_clock, std::chrono::system_clock;
  const std::uint64_t seconds = argc > 1 ? std::strtoull(argv[1], nullptr, 10) : 8;

  const nk::UniqueFd timer(::timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC));
  if (!timer) nk::throw_errno("timerfd_create");

  itimerspec setting{};              // {} = all zero
  setting.it_value.tv_sec = 1;       // the first time after 1 second
  setting.it_interval.tv_sec = 1;    // then every second
  if (::timerfd_settime(timer.get(), 0, &setting, nullptr) < 0) nk::throw_errno("timerfd_settime");

  const auto wall_start = system_clock::now();
  const auto steady_start = steady_clock::now();
  std::uint64_t total = 0;

  nk::EventLoop loop;
  loop.add(timer.get(), EPOLLIN, [&](std::uint32_t) {
    std::uint64_t expirations = 0;   // how often it fired since the last read
    if (::read(timer.get(), &expirations, sizeof expirations) < 0) nk::throw_errno("read timer");
    total += expirations;

    const std::chrono::duration<double> wall = system_clock::now() - wall_start;
    const std::chrono::duration<double> steady = steady_clock::now() - steady_start;
    std::cout << std::fixed << std::setprecision(2) << "fired " << expirations << "x, total "
              << total << "   wall +" << wall.count() << " s   steady +" << steady.count()
              << " s" << std::endl;

    if (total == 3) {
      std::cout << "  ... busy for 2.5 seconds ..." << std::endl;
      std::this_thread::sleep_for(std::chrono::milliseconds(2500));  // never do this in a handler
    }
    if (total >= seconds) loop.stop();
  });
  loop.run();
}
```

- `TFD_NONBLOCK` and `TFD_CLOEXEC` are the flags you know from sockets, with a new prefix. Non-blocking means that a `read` too early gives `EAGAIN` and does not wait.
- `itimerspec setting{}` sets every field to zero. Then only the fields we mean are filled in.
- The third argument of `timerfd_settime` is a pointer to the new setting. The fourth could receive the old one. We don't need it, so it is `nullptr`. The `0` means that `it_value` is counted from now.
- `std::chrono::duration<double>` holds seconds with a fraction, which is handy for printing.

## Run it

```text
pi@sentinel:~/course/code $ cmake -S m14-timers-signals -B build/m14
pi@sentinel:~/course/code $ cmake --build build/m14 -j2
pi@sentinel:~/course/code $ ./build/m14/ticker
fired 1x, total 1   wall +1.00 s   steady +1.00 s
fired 1x, total 2   wall +2.00 s   steady +2.00 s
fired 1x, total 3   wall +3.00 s   steady +3.00 s
  ... busy for 2.5 seconds ...
fired 2x, total 5   wall +5.50 s   steady +5.50 s
fired 1x, total 6   wall +6.00 s   steady +6.00 s
fired 1x, total 7   wall +7.00 s   steady +7.00 s
fired 1x, total 8   wall +8.00 s   steady +8.00 s
```

Look at the line with `2x`. The rings at 4 and 5 seconds happened while the handler was busy. Nothing was lost: the count says 2. And the next ring comes at 6.00, not at 6.50. The timer keeps its own rhythm, however late you are. A loop with `sleep(1)` would have drifted.

> **On the bench:** Make the wall clock jump. You need two SSH windows, and `sudo`, because the date belongs to the whole system. First switch off the automatic correction with `sudo timedatectl set-ntp false`, then start `./build/m14/ticker 20`. In the second window, type `sudo date -s "+1 hour"`. When the program has ended, type `sudo timedatectl set-ntp true`, and the Pi corrects its clock.

Expected on the Pi, if you type the `date` command after the sixth ring:

```text
fired 1x, total 6   wall +6.00 s   steady +6.00 s
fired 1x, total 7   wall +3607.00 s   steady +7.00 s
```

The timer did not notice. Had it used the wall clock, your device would think that an hour had passed.

## Check yourself

1. You want a timer that fires once, 1,500 ms from now. What are the four numbers in the `itimerspec`?

<details><summary>Answer</summary><code>it_value</code> is 1 second and 500,000,000 nanoseconds. <code>it_interval</code> is 0 and 0, so it does not repeat.</details>

2. A 100 ms timer runs, and another handler takes 350 ms. What does the next `read` of the timer return?

<details><summary>Answer</summary>3 or 4, depending on where in the interval the slow handler started. The number says how many rings you missed.</details>

3. Your log should say when a reading was taken. Which clock?

<details><summary>Answer</summary>The wall clock, <code>system_clock</code>. People want a date. But never subtract two such values to find out how long something took.</details>

## Recap

- A timerfd turns "time is up" into a readable descriptor, so the event loop can wait for it.
- Delays and timeouts use the monotonic clock, because the wall clock of a Pi jumps.
- Read the 8-byte count in every timer handler. A first time of zero switches the timer off.

Your program can now act on its own. It still cannot be asked to stop politely: Ctrl-C kills it on the spot. That is the next lesson.
