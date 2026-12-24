# Wrong by a hundred thousand: data races, mutexes and atomics

**Where we are.** In lesson 1 every helper thread had its own client and its own descriptor. They never touched the same thing. A real server has shared things: a counter, the latest reading, the LEDs. Now we let four threads change one number, without any precaution.

## See it go wrong

Think of four doors to a museum, with a guard at each. The guards share one sheet of paper with the number of visitors on it.

```cpp
// Four threads count visitors in one shared variable. The total is wrong: this is a data race.
#include <iostream>
#include <thread>
#include <vector>

constexpr int kThreads = 4;
constexpr int kVisitorsEach = 100'000;

int main() {
  int visitors = 0;
  {
    std::vector<std::jthread> doors;
    for (int i = 0; i < kThreads; ++i) {
      doors.emplace_back([&visitors] {
        for (int n = 0; n < kVisitorsEach; ++n) {
          ++visitors;
        }
      });
    }
  }   // the vector ends here, so all four threads have finished
  std::cout << "expected " << kThreads * kVisitorsEach << ", counted " << visitors << "\n";
}
```

Three runs, on a PC with two cores:

```text
pi@sentinel:~/course/code $ ./build/m12/lost_visitors
expected 400000, counted 302691
pi@sentinel:~/course/code $ ./build/m12/lost_visitors
expected 400000, counted 400000
pi@sentinel:~/course/code $ ./build/m12/lost_visitors
expected 400000, counted 300913
```

A hundred thousand visitors are missing, and there was no crash and no warning. The second run is the nasty one: it is right, by luck. If you had tested once and seen that run, you would have shipped the bug.

## Why numbers disappear

`++visitors` looks like one step. For the processor it is three: read the number, add one, write it back. Another thread can come in between:

```text
door 1              visitors        door 2
------              --------        ------
read 7                 7
                       7            read 7
add: 8                 7            add: 8
write 8                8
                       8            write 8
two people came in, the sheet says 8
```

> **Key term — data race:** two threads use the same memory at the same time, at least one of them writes, and nothing makes them take turns. In C++ the behaviour of such a program is undefined: any result is possible, not only a slightly wrong one.

If all threads only read, there is no race. If only one thread uses the object, there is no race.

## Let a tool find it

You cannot find races by looking at the output, as the second run showed. **ThreadSanitizer**, TSan for short, is a relative of AddressSanitizer from module 01. It watches every memory access and every handover between threads, and it reports two accesses that nothing keeps apart.

```text
$ g++ -std=c++20 -Wall -Wextra -g -fsanitize=thread \
    m12-threads/demos/lost_visitors.cpp -o /tmp/lost_visitors
$ /tmp/lost_visitors
==================
WARNING: ThreadSanitizer: data race (pid=12713)
  Write of size 4 at 0x7fffc8d798d0 by thread T4:
    #0 operator() m12-threads/demos/lost_visitors.cpp:16 …
    …
  Previous write of size 4 at 0x7fffc8d798d0 by thread T3:
    #0 operator() m12-threads/demos/lost_visitors.cpp:16 …
    …
  Location is stack of main thread.
  …
  Thread T4 (tid=12718, running) created by main thread at:
    …
    #7 main m12-threads/demos/lost_visitors.cpp:14 …
  …
SUMMARY: ThreadSanitizer: data race …/lost_visitors.cpp:16 in operator()
==================
…
expected 400000, counted 242889
ThreadSanitizer: reported 2 warnings
```

This is a real run, with the long lines cut at `…`. Read it like an ASan report, from the top:

1. **The first line** names the problem: data race.
2. **Two accesses follow.** Each has a direction (write), a size (4 bytes, an `int`) and a thread (T4 and T3). The first line below each that names your file says where. Here both are line 16, `++visitors`. `operator()` is the lambda.
3. **Location** says what kind of memory it is: a local variable of the main thread.
4. **"created by"** shows where each thread was started: line 14.

The two accesses do not have to collide in this run. TSan reports that nothing *prevents* it. Like ASan, it only sees code that runs.

> **Pi 4B limit:** TSan makes a program several times slower and needs much more memory. Use it for tests on the Pi, never on the finished device. It cannot be combined with `-fsanitize=address`, so test with one after the other. If it stops at once with a message about its memory layout, start the program with `setarch -R /tmp/lost_visitors`. Linux normally places a program's memory at random addresses, which makes life harder for attackers. `setarch -R` runs one program without that, and TSan finds the layout it expects.

## Taking turns: the mutex

The guards need a rule: only the one who holds the key may touch the sheet. A **mutex** is that key.

> **Key term — mutex:** an object that at most one thread can hold ("lock") at a time. A thread that wants to lock it while another holds it sleeps until it is free. The name comes from *mutual exclusion*.

You could call `lock()` and `unlock()` yourself. But then a `return` or an exception in between leaves the mutex locked for ever. You know the cure from module 02: RAII. `std::lock_guard` locks in its constructor and unlocks in its destructor.

```cpp
// The same count, repaired in two ways: with a mutex and with an atomic counter.
#include <atomic>
#include <iostream>
#include <mutex>
#include <thread>
#include <vector>

constexpr int kThreads = 4;
constexpr int kVisitorsEach = 100'000;

struct Tally {
  std::mutex mutex;            // guards the two members below
  int visitors = 0;
  int even_visitors = 0;
};

int main() {
  Tally tally;
  std::atomic<int> counter = 0;
  {
    std::vector<std::jthread> doors;
    for (int i = 0; i < kThreads; ++i) {
      doors.emplace_back([&tally, &counter] {
        for (int n = 0; n < kVisitorsEach; ++n) {
          {
            std::lock_guard lock(tally.mutex);   // wait for the key, then hold it
            ++tally.visitors;
            if (tally.visitors % 2 == 0) ++tally.even_visitors;
          }                                      // the key goes back here
          ++counter;                             // one indivisible step, no mutex needed
        }
      });
    }
  }
  std::cout << "expected " << kThreads * kVisitorsEach << "\n"
            << "mutex    " << tally.visitors << ", of which even " << tally.even_visitors << "\n"
            << "atomic   " << counter << "\n";
}
```

- The extra braces inside the loop decide how long the lock is held. At the closing brace `lock` is destroyed, and the next guard can have the key.
- The mutex sits in the same struct as its data, and a comment says what it guards. C++ does not check this connection. The comment is for you, and TSan checks it for you.
- `visitors` and `even_visitors` belong together. Between the two lines they do not match. Because every access holds the same mutex, no other thread can see that moment.

```text
pi@sentinel:~/course/code $ ./build/m12/counted_visitors
expected 400000
mutex    400000, of which even 200000
atomic   400000
```

Built with `-fsanitize=thread`, it prints the same and TSan stays silent.

The rule has no exceptions: **every** access to shared data holds the mutex, reads too. A read without the lock may see a value that is half old and half new.

> **Common mistake:** `std::lock_guard{tally.mutex};` without a name. This creates a guard that is destroyed at the end of the same line, so nothing is protected. GCC 14 warns about it. Give the guard a name: `std::lock_guard lock(tally.mutex);`

## One number: std::atomic

For a single counter or flag there is something smaller. With `std::atomic<int>`, `++counter` is one step that cannot be divided. No mutex is needed.

| You share… | Use |
|---|---|
| a counter, or a flag such as `std::atomic<bool> stop` | `std::atomic` |
| several values that must fit together | one mutex for all of them |
| a string, a vector, a sensor, an LED | a mutex |
| nothing, because one thread owns it | nothing: the best answer |

Two atomics next to each other are two separate steps. `if (count > 0) --count;` is two steps as well, even if `count` is atomic: another thread can come in between the check and the change. In this course we use atomics only for single flags and counters.

> **Coming from C#:** Any object can be used in `lock (obj)`. In C++ the mutex is an object of its own, and you must keep track of what it guards. `++` on a shared `int` is just as broken in C#; `Interlocked.Increment` matches `std::atomic`. The word `volatile` misleads most. In C++ it is a message to the compiler only: "really do every read and write of this variable". It does not make threads take turns, and `++` on a `volatile int` still has three steps. If you see `volatile bool stop`, replace it with `std::atomic<bool>`. (Lesson 5 shows the one use we have for it, in a time measurement.)

> **On the bench:** Run `lost_visitors` ten times on the Pi. With four cores all four threads really run at once. Compare how often the result is right with the PC's runs above. Then build the TSan version on the Pi and find line 16 in the report.

## Check yourself

1. One thread writes `latest_temperature`, and three only read it. Is a mutex needed?
<details><summary>Answer</summary>Yes, or a <code>std::atomic&lt;double&gt;</code>. One writer is enough for a race. The readers must lock too.</details>

2. A program ran a thousand times with the right result. Is it free of data races?
<details><summary>Answer</summary>That proves nothing. The timing may be lucky here and unlucky on the Pi. One silent run with TSan tells you more, and it only covers the code that ran.</details>

3. Thread A holds `mutex_1` while it changes a list. Thread B holds `mutex_2` while it reads the same list. What happens?
<details><summary>Answer</summary>A data race. Both hold a key, but not the same one, so neither has to wait.</details>

## Recap

- Two threads, one memory location, at least one write, no turns: a data race, and the behaviour is undefined.
- `-fsanitize=thread` finds races that look like correct results.
- `std::lock_guard` holds a mutex for exactly one scope; `std::atomic` is enough for one flag or counter.

Now threads can share data without breaking it. But how does one thread tell another that there is something new? Asking all the time is a poor answer, as the next lesson measures.
