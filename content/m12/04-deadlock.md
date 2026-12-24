# Everybody waits: deadlock

**Where we are.** A mutex makes threads take turns (lesson 2), and a condition variable makes them wait for news (lesson 3). Both tools make a thread wait for another one. This lesson is about what happens when A waits for B while B waits for A, and about keeping locks so small that it cannot happen.

## Two people, two keys

A workshop has two rooms, and each has one key. Ann takes the key to the sensor room. Ben takes the key to the LED room. Now Ann also needs the LED key, and Ben also needs the sensor key. Each is polite and waits, holding on to the key they have. They wait there today.

> **Key term — deadlock:** a circle of threads in which each holds something that the next one needs. No one can go on, and nothing gets better with time.

```text
thread 2                     thread 3
holds sensor_mutex           holds leds_mutex
     |                            |
     |  wants leds_mutex          |  wants sensor_mutex
     +--------------------------> |
     | <--------------------------+
```

A race gives wrong results. A deadlock gives none: the program stands still and uses no processor time. On your device it looks like this: the LEDs are frozen, and no error is in the log.

## See it in C++

```cpp
// Two threads need the same two mutexes and take them in a different order. Both wait for ever.
//   deadlock          hangs: stop it with Ctrl-C
//   deadlock turns    one thread after the other: works, but the mistake is still there
//   deadlock fixed    takes both mutexes in one step
#include <chrono>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>

using namespace std::chrono_literals;

std::mutex sensor_mutex;
std::mutex leds_mutex;

void show_temperature() {
  std::lock_guard sensor(sensor_mutex);
  std::this_thread::sleep_for(100ms);     // reading the sensor takes a moment
  std::lock_guard leds(leds_mutex);       // then the result goes to the LEDs
  std::cout << "temperature shown\n";
}

void show_error() {
  std::lock_guard leds(leds_mutex);
  std::this_thread::sleep_for(100ms);     // switching the LEDs
  std::lock_guard sensor(sensor_mutex);   // then have a look at the sensor
  std::cout << "error shown\n";
}

void show_temperature_fixed() {
  std::scoped_lock both(sensor_mutex, leds_mutex);
  std::this_thread::sleep_for(100ms);
  std::cout << "temperature shown\n";
}

void show_error_fixed() {
  std::scoped_lock both(leds_mutex, sensor_mutex);   // here the order does not matter
  std::this_thread::sleep_for(100ms);
  std::cout << "error shown\n";
}

int main(int argc, char** argv) {
  const std::string mode = argc > 1 ? argv[1] : "";
  const bool fixed = mode == "fixed";
  {
    std::jthread first(fixed ? show_temperature_fixed : show_temperature);
    if (mode == "turns") first.join();   // wait here, so that the two never meet
    std::jthread second(fixed ? show_error_fixed : show_error);
  }
  std::cout << "both finished\n";
}
```

- `show_temperature` locks the sensor first and the LEDs second. `show_error` does it the other way round. Each function is fine on its own.
- The `sleep_for` makes the collision certain. In a real program the gap is a few microseconds wide, and the deadlock appears once a month.
- `std::scoped_lock` takes several mutexes at once. In GCC's library it waits for one of them and then only *tries* the others. If one is taken, it gives back what it has and starts again. So it never waits while it holds something, and there can be no circle. It does not sort the mutexes, and it needs no agreed order. Its destructor unlocks all of them.
- `first.join()` in the mode `turns` waits for the first thread before the second one starts.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m12/deadlock fixed
temperature shown
error shown
both finished
pi@sentinel:~/course/code $ ./build/m12/deadlock
```

Nothing. No output, no prompt. Stop it with Ctrl-C and ask gdb, which you know from module 01, where the threads are. Start the program inside gdb, wait two seconds, and press Ctrl-C there:

```text
pi@sentinel:~/course/code $ gdb -q ./build/m12/deadlock
(gdb) run
^C
Thread 1 "deadlock" received signal SIGINT, Interrupt.
(gdb) | thread apply all backtrace | grep -E "^Thread|deadlock.cpp"
Thread 3 (Thread 0x7ffff6ffe6c0 (LWP 13292) "deadlock"):
#7  0x… in show_error () at m12-threads/demos/deadlock.cpp:26
Thread 2 (Thread 0x7ffff77ff6c0 (LWP 13291) "deadlock"):
#7  0x… in show_temperature () at m12-threads/demos/deadlock.cpp:19
Thread 1 (Thread 0x7ffff7e8b740 (LWP 13288) "deadlock"):
#7  0x… in main (argc=1, …) at m12-threads/demos/deadlock.cpp:49
```

In module 01 you used `backtrace` for the one thread there was. `thread apply all` runs a command for every thread, one after the other. That is a lot of text, so we filter it. gdb has a command of its own for that, and its name is `|`: write `|`, a gdb command, another `|`, and a shell command that receives the output. Here `grep` keeps the lines about our file. Line 26 is the second lock in `show_error`, line 19 the second lock in `show_temperature`. Thread 1 is `main`, waiting at the end of the block for the other two. There is the circle, with line numbers.

## Find it before it happens

A deadlock that appears once a month is hard to catch in the act. TSan does not need the act. It notes the order in which locks are taken, and complains if two orders contradict each other. In the mode `turns` the two threads never meet, and the program works:

```text
$ g++ -std=c++20 -Wall -Wextra -g -fsanitize=thread \
    m12-threads/demos/deadlock.cpp -o /tmp/deadlock
$ /tmp/deadlock turns
WARNING: ThreadSanitizer: lock-order-inversion (potential deadlock) …
  Cycle in lock order graph: M0 (0x…1a0) => M1 (0x…1e0) => M0
  …
    #4 show_temperature() m12-threads/demos/deadlock.cpp:19 …
  …
    #4 show_error() m12-threads/demos/deadlock.cpp:26 …
  …
temperature shown
error shown
both finished
ThreadSanitizer: reported 1 warnings
```

The two threads ran strictly one after the other, the output is right, and TSan warns all the same. It names both lines. With `fixed` it stays silent.

## Rules that keep you out of trouble

| Rule | Why |
|---|---|
| Hold one mutex at a time | Two locks are what it takes to form a circle of locks |
| If you need two, take them together with `std::scoped_lock` | It cares about the order |
| Hold a lock only while you touch the data | Others wait less |
| Never wait for the network, a person, `sleep_for` or a `join` while you hold a lock | Everybody who needs the lock waits too |
| Do not call a function that somebody handed to you while you hold a lock | It may want the same lock |

The fourth rule deserves a closer look, because it brings module 08's problem back through the side door:

```cpp
std::lock_guard lock(leds_mutex);
bench.red->set(true);
nk::send_all(fd, reply);        // the client does not read, and send_all waits
```

You have a thread per client, and still one slow client blocks everyone who wants the LEDs. Copy what you need, let go of the lock, then send:

```cpp
std::string reply;
{
  std::lock_guard lock(leds_mutex);
  bench.red->set(true);
  reply = "red is on\n";
}                                       // unlocked here
nk::send_all(fd, nk::as_bytes(reply));  // this may take as long as it likes
```

A condition variable is not an exception to the rule. Its `wait` lets go of its mutex while it sleeps. It does not let go of a *second* mutex that you also hold.

> **Coming from C#:** `lock` lets the same thread enter twice. `std::mutex` does not. If a function holds a mutex and calls another function that locks the same one, the thread waits for itself. A small test of ours printed the first line and then hung. (Strictly, the behaviour is undefined.) And C# refuses to compile an `await` inside a `lock` block. C++ has no such guard: `send_all` under a `lock_guard` compiles without a word.

> **Common mistake:** A class whose public functions lock the mutex and also call each other. Lock in the public functions only, and let them call private helpers that expect the lock to be held already.

> **Pi 4B limit:** The Pi has a hardware watchdog that can restart a frozen device. Module 21 uses it. It is the last net, not a repair: a device that restarts once a month still loses what it was doing.

> **On the bench:** Run `./build/m12/deadlock` in one SSH window. In a second one, type `top -p $(pgrep deadlock)`. `top` shows running programs and refreshes itself, and `-p` limits it to one process number. Your program is there, at 0 % CPU. (Press `q` to leave.) Remember the picture: a hanging program with no load is waiting for something, and gdb can tell you for what.

## Check yourself

1. Thread 1 locks A, then B. Thread 2 locks A, then B. Can these two deadlock?
<details><summary>Answer</summary>No. Whoever has A can go on to B. The other one waits before it holds anything. A deadlock needs opposite orders.</details>

2. A job holds `desk_mutex` and calls `helper.join()`. The helper needs `desk_mutex` to finish. What happens?
<details><summary>Answer</summary>A deadlock. One of the two things waited for is a thread, not a mutex, but the circle is the same.</details>

3. Your server answers nobody and uses 100 % of a core. Is it a deadlock?
<details><summary>Answer</summary>Not a deadlock of mutexes: threads that wait there sleep. Look for a loop that never ends.</details>

## Recap

- A deadlock is a circle of waiting. gdb shows it, and TSan warns about it in advance.
- One lock at a time is safest; for two, use `std::scoped_lock`.
- Never hold a lock while you wait for something slow.

You can now start threads, share data and wait safely. One question is left: how many threads should a program have? The next lesson measures what they cost.
