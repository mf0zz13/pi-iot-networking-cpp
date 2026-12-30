# Handing in a job: lambdas, and time with a unit

**Where we are.** Since lesson 8 you can put functions into a library. "Read the sensor five times, once a second" should be one of them. But the library can't know what "read the sensor" means in your program. The **five times, once a second** part is always the same, and the job is different each time. So the job has to be handed in.

## A function that you can pass on

You hire somebody to ring a bell every hour. You don't teach them about hours, and they don't ask what the bell is for. You hand over a slip of paper: "do this".

In C++ that slip is a **lambda**: a function without a name, written where you need it.

```text
 [last, &sum](int i) { ...; return i < last; }
  ----+-----  --+--    ----------+---------
   captures  parameters         body
```

> **Key term — capture:** the local variables that a lambda takes along from its surroundings. `last` copies the value, now. `&sum` refers to the original variable.

If you leave out `last`, the compiler refuses: `'last' is not captured`. C++ has a few exceptions, such as a `const int` with a fixed value. There is also a short form, `[&]`, that captures whatever is needed. In this module we do without both. We list every local variable that a lambda uses, and then the brackets tell the whole story.

To **store** a lambda, or to take one as a parameter, you need a type for it. `std::function<bool(int)>`, from `<functional>`, holds anything that can be called with an `int` and returns a `bool`.

Everything you have learned about ownership holds here without change:

| Capture | Meaning | Mind that |
|---|---|---|
| `[fd]` with `int fd` | copies the number: borrowed | the owner must live longer than the lambda |
| `[&sum]` | a reference to `sum` | `sum` must live longer than the lambda |
| `[p = std::move(p)]` | the lambda becomes the owner | it can't be copied any more if `p` can't |

The last row has a consequence. What goes into a `std::function` must be copyable. A lambda that owns a `std::unique_ptr` is not, and the compiler refuses: `std::function target must be copy-constructible`.

> **Coming from C#:** `std::function<bool(int)>` is close to `Func<int, bool>`. But the C# compiler captures variables silently and keeps them alive for as long as the lambda needs them. A C++ lambda keeps alive only what it holds itself: a copy, or something that was moved into it. A reference keeps nothing alive. A lambda with `[&sum]` that is called after `sum` has ended is lesson 6's dangling view again.

## Time that has a unit

`sleep(1)` in module 01 waited a second. What would `wait(200)` wait? In `std::chrono`, from `<chrono>`, the unit is part of the type:

```cpp
using namespace std::chrono_literals;      // allows 200ms and 2s
std::chrono::milliseconds pause = 200ms;
pause = 2s;                                // fine: becomes 2000 ms
```

Seconds turn into milliseconds by themselves, because nothing is lost. The other way round, `std::chrono::seconds s = 1700ms;` is a compiler error. You have to ask for it with `duration_cast`, which cuts 1700 ms down to 1 s. A bare number is no duration at all. `.count()` gives you the number back, for printing.

There are two clocks to know. `system_clock` tells the date and the time of day. `steady_clock` is a stopwatch: it only goes forward and knows nothing about the date.

> **Pi 4B limit:** The Pi 4B has no clock that runs on a battery. After power-up its date can be wrong until it has asked the network, and then `system_clock` jumps. Measure how long something takes with `steady_clock`. It doesn't jump.

## See it in C++

The library is `demos/repeat.hpp`:

```cpp
// A one-function header-only library: run a job several times, at a steady pace.
#pragma once
#include <chrono>
#include <functional>
#include <thread>

namespace pace {

// Calls job(1), job(2), ... job(count) and returns how many calls it made.
// A count below 1 means no call at all. Stops early when the job returns false. If a job takes
// longer than the interval, the next calls follow without a pause until the schedule is reached
// again.
inline int repeat(int count, std::chrono::milliseconds interval,
                  const std::function<bool(int)>& job) {
  if (count < 1) return 0;
  auto due = std::chrono::steady_clock::now();
  for (int i = 1; i <= count; ++i) {
    if (!job(i)) return i;
    if (i == count) break;
    due += interval;  // from the previous due time, so the job's own time does not add up
    std::this_thread::sleep_until(due);
  }
  return count;
}

}  // namespace pace
```

And `demos/repeat_demo.cpp` hands it a job:

```cpp
// Hands a small function, written on the spot, to the library in repeat.hpp.
#include <iostream>

#include "repeat.hpp"

int main() {
  using namespace std::chrono_literals;  // lets us write 200ms

  int sum = 0;
  int last = 4;  // the job says "enough" at this call

  const auto start = std::chrono::steady_clock::now();
  const int calls = pace::repeat(10, 200ms, [last, &sum](int i) {
    sum += i;
    std::cout << "call " << i << ", sum " << sum << std::endl;
    return i < last;  // false: enough
  });
  const auto elapsed = std::chrono::steady_clock::now() - start;

  std::cout << calls << " calls, sum " << sum << ", "
            << std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count() << " ms\n";
  return 0;
}
```

- `repeat` knows a pace and a job, and nothing else. It tells the job the number of the call, starting at 1.
- The job answers with its return value: `true` for "go on", `false` for "enough". A call that answers `false` counts as well.
- `[last, &sum]`: the lambda carries its own copy of `last` and changes the real `sum`. Both live in `main`, and `main` is still there while `repeat` runs.
- `steady_clock::now()` returns an instant, a point in time. The name of its type is `std::chrono::steady_clock::time_point`. One instant minus another gives a duration, and that is what `elapsed` holds.
- `std::this_thread::sleep_until` comes from `<thread>`, a header that module 12 explains. Here it only puts our program to sleep.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m02/repeat_demo
call 1, sum 1
call 2, sum 3
call 3, sum 6
call 4, sum 10
4 calls, sum 10, 600 ms
```

Ten calls were allowed, and the job stopped after four. Four calls have three pauses between them, which makes 600 ms. Yours may show a few more: Linux promises not to wake you too early, but not to be exact.

## Until, not for

`repeat` sleeps **until** a moment, not **for** a length of time. The difference shows when the job itself takes time. Say it needs 50 ms, with an interval of 200 ms:

| Start of | with `sleep_until(due)` | with `sleep_for(interval)` |
|---|---|---|
| call 1 | 0 ms | 0 ms |
| call 2 | 200 ms | 250 ms |
| call 3 | 400 ms | 500 ms |
| call 11 | 2000 ms | 2500 ms |

With `sleep_for`, the 50 ms are added every time. Call 4 comes at 750 ms, and call 5 at 1000 ms, when call 6 should start. A log with one line per second drifts away from the clock.

And if one call takes longer than the interval? Then `due` is already in the past, and `sleep_until` returns at once. We tried it with an interval of 200 ms and a first call that took 500 ms. All others took 50 ms:

```text
1 at 0
2 at 500
3 at 550
4 at 604
5 at 800
6 at 1000
```

Calls 2, 3 and 4 follow each other without a pause. Call 4 is only 4 ms late, and calls 5 and 6 start on their marks again. **`repeat` catches up, and it leaves nothing out.**

With `sleep_for`, the same slow first call has another end. We tried that as well: call 2 started at 700 ms and call 3 at 950 ms. The delay stays for good.

```visual
file: until-not-for.html
caption: One step is 200 ms. Play the first case to the end. Then choose the second and play that.
text: Time runs from top to bottom, from 0 to 1000 ms. In the middle are the marks at which a call is due: 0, 200, 400, 600, 800 and 1000. On the left are the calls of a program that uses sleep_until, on the right those of a program that uses sleep_for. A field below says how late the latest call started. A line moves down by 200 ms with each step. There are two cases.
  First case, every call takes 50 ms. On the left the calls 1 to 6 start at 0, 200, 400, 600, 800 and 1000, each on its mark. On the right they start at 0, 250, 500, 750 and 1000. Every job adds its own 50 ms to the delay. At 1000 ms the left program starts call 6, and the right one only call 5, a whole interval late.
  Second case, the first call takes 500 ms. On both sides call 1 is still busy at 200 and at 400, when the calls 2 and 3 are due. On the left, calls 2, 3 and 4 then follow without a pause at 500, 550 and 604. They are 300, 150 and 4 ms late, and marked as late. Calls 5 and 6 are on their marks again, at 800 and 1000. On the right the program sleeps its 200 ms all the same. Call 2 comes at 700, 500 ms late, and call 3 at 950, 550 ms late.
  So sleep_until catches up and leaves nothing out, and with sleep_for the delay stays.
  The picture is a simulation. In the second case it uses the measured times from the text.
```

> **Common mistake:** Capturing everything by reference, with `[&]`. It compiles, and you no longer see what the lambda depends on. When it is stored and called later, nobody notices that one of those variables is gone. Name what you capture.

> **On the bench:** Measure from outside: `time ./build/m02/repeat_demo`. `real` was 0.612 s in our run, and `user`, the time in which the processor worked for the program, 0.005 s. While your program sleeps, the core is free, and a small board stays cool.

## Check yourself

1. `pace::repeat(6, 1s, job)`. The first call of the job takes 3.5 s, every other call 0.1 s. When do the calls 2 to 5 start?

<details><summary>Answer</summary>After 3.5, 3.6, 3.7 and 4.0 s. Calls 2, 3 and 4 were due at 1, 2 and 3 s. Those moments have passed, so each call starts as soon as the one before it is finished. Call 5 is due at 4 s, and that is still ahead at 3.8 s. So <code>repeat</code> sleeps until then.</details>

2. A function has a local `int x = 5;`. It puts a lambda into a `std::function` and returns it. Must the lambda capture `[x]` or `[&x]`?

<details><summary>Answer</summary><code>[x]</code>. The lambda then carries its own 5. With <code>[&amp;x]</code> it would refer to a variable that ended when the function returned.</details>

3. The job throws an exception in call 3. What does `repeat` do?

<details><summary>Answer</summary>Nothing. It has no <code>catch</code>, so the exception passes through it to whoever called <code>repeat</code>. Calls 4 and later never happen.</details>

## Recap

- A lambda is a function you can pass on. Its captures follow the rules for owning and borrowing. `std::function` stores one.
- `std::chrono` puts the unit into the type. Measure with `steady_clock`.
- `sleep_until` keeps a schedule, and `sleep_for` lets the job's own time add up.

That is the whole toolbox. In the tutorial you build a temperature logger from it, and in the lab you write the first two headers of netkit.
