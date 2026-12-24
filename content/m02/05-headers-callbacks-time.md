# A library in one header: namespaces, lambdas and time

**Where we are.** You can own a descriptor (lessons 2 and 3) and lend it (lesson 4). So far every program carried its own copy of each helper. From today you collect them in **netkit**, your own library, which grows with every lab and ends up inside the finished device. This lesson shows how such a library is laid out. The example is a helper that calls a function at a steady pace.

## A library that is only headers

`#include` is copy and paste. The compiler replaces the line with the content of the file. So the simplest library is a file with complete functions in it, a **header-only** library. Nothing has to be built or installed first. The price is that every program compiles the code again. For small headers that is a fair price, even on a Pi.

Three rules make it work:

| Rule | Without it |
|---|---|
| `#pragma once` at the top | a header included twice defines everything twice: compiler error |
| `inline` before each function | two `.cpp` files that include it both contain the function: linker error |
| everything inside a `namespace` | your `reset` or `log` collides with someone else's |

`inline` here means: "this function may appear in several source files; they are all the same one, keep one". Functions written inside a class have it automatically. A function outside a class needs the word. Forget it, and a program with two source files fails at the last step:

```text
multiple definition of `answer()'; ... first defined here
```

> **Key term — namespace:** a named region for names. In `namespace nk { class UniqueFd … }`, the class's full name is `nk::UniqueFd`. You have used one from the first day: `std`.

> **Coming from C#:** A C++ namespace looks the same, and `using` can shorten names as well. Never write `using namespace …` in a header, though. An include is a paste, so you would force it on everyone who includes the file. In a `.cpp` file, inside a function, it is a matter of taste.

netkit's headers live in a folder `nk`, and a program writes `#include "nk/unique_fd.hpp"`. The compiler must know where the folder `nk` is. The flag `-I` adds a place to search: `g++ -I path/to/include …`. The course's CMake files pass the folders for you. First comes the `include` folder of the lab you are working on, such as `m02-systems-cpp/lab/starter/include`. After it comes `netkit/include`, which holds finished copies of all headers. The first match wins, so a lab always uses *your* version of the header it is about.

## A function as a value

"Read the sensor five times, once a second." The *five times, once a second* part is the same for any job. We want to write it once and hand the job in. For that we need a function that can be passed around like a number. A **lambda** is a function without a name, written where you need it:

```text
[fd, &written](int i) { ...; return true; }
 -----+-------  --+--   -------+--------
   captures   parameters     body
```

> **Key term — capture:** the variables a lambda takes along from its surroundings. `fd` copies the value, now. `&written` refers to the original variable. A local variable that is not in the brackets cannot be used.

What you learned about ownership applies here without change:

| Capture | Meaning | Mind that |
|---|---|---|
| `[fd]` with `int fd` | copies the number: a borrow | the owner must live longer than the lambda |
| `[&x]` | a reference to `x` | `x` must live longer than the lambda |
| `[g = std::move(g)]` | the lambda becomes the owner | if `g` cannot be copied, neither can the lambda |

> **Coming from C#:** The C# compiler captures variables silently and keeps them alive for as long as the lambda needs them. C++ makes you list them and keeps nothing alive. A lambda with `&x` that is stored and called after `x` has ended is lesson 4's dangling view again.

To *store* a lambda or take one as a parameter, you need a type. `std::function<bool(int)>`, from `<functional>`, holds anything that can be called with an `int` and returns a `bool`. It is close to C#'s `Func<int, bool>`. One limit: what goes into a `std::function` must be copyable. A lambda that has moved a move-only owner into itself, such as a `std::unique_ptr`, does not fit, and the compiler says so.

## Time that has a unit

`sleep(1)` waited a second in module 01. What does `wait(200)` wait? In `std::chrono` the unit is part of the type:

```cpp
std::chrono::milliseconds pause = 200ms;   // the suffix needs: using namespace std::chrono_literals;
pause = 2s;                                // fine: becomes 2000 ms
```

Seconds convert to milliseconds by themselves, because nothing is lost. The other way round you must ask, with `duration_cast`, because 1700 ms becomes 1 s. A plain number does not turn into a duration at all. `.count()` gives you the bare number for printing.

There are two clocks you need to know. `system_clock` tells the date and time. `steady_clock` only ever goes forward and has nothing to do with the date. It is a stopwatch.

> **Pi 4B limit:** The Pi 4B has no battery-backed clock. After power-up its date is wrong until it has asked the network, and then `system_clock` jumps. Measure how long something took with `steady_clock`. It does not jump.

## See it in C++

The library is one file, `demos/repeat.hpp`:

```cpp
// A one-function header-only library: run a job several times, at a steady pace.
#pragma once
#include <chrono>
#include <functional>
#include <thread>

namespace pace {

// Calls job(1), job(2), ... job(count). Stops early when the job returns false.
inline int repeat(int count, std::chrono::milliseconds interval,
                  const std::function<bool(int)>& job) {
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

And this is a program that uses it, `demos/repeat_demo.cpp`:

```cpp
// Hands a small function, written on the spot, to the library in repeat.hpp.
#include <unistd.h>
#include <iostream>
#include <string>

#include "repeat.hpp"

int main() {
  using namespace std::chrono_literals;  // lets us write 200ms

  int fd = 1;  // standard output; we borrow it, so nobody closes it
  std::size_t written = 0;

  const auto start = std::chrono::steady_clock::now();
  const int calls = pace::repeat(5, 200ms, [fd, &written](int i) {
    const std::string line = "call " + std::to_string(i) + "\n";
    const ssize_t put = write(fd, line.data(), line.size());
    if (put < 0) return false;
    written += static_cast<std::size_t>(put);
    return i < 4;  // enough after four
  });
  const auto elapsed = std::chrono::steady_clock::now() - start;

  std::cout << calls << " calls, " << written << " bytes, "
            << std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count() << " ms\n";
  return 0;
}
```

- `repeat` knows nothing about descriptors or sensors. It knows a pace and a job. It hands the job the number of the call, starting at 1, and returns how many calls it made. A call that answered `false` is counted.
- `sleep_until(due)` waits for a moment instead of a length of time. If the job takes 30 ms, the pause is 170 ms, and call 4 still starts 600 ms after call 1. With `sleep_for(interval)`, those 30 ms would be added every time, and a log with one line per second would drift.
- `sleep_until` comes from `<thread>`, a header you will meet properly in module 12. Here it only puts our program to sleep.
- `[fd, &written]`: the lambda takes a copy of the number and a reference to the counter. Both live in `main`, and `main` is still running when the lambda is called.
- `return i < 4;` stops after four calls although five were allowed. The job talks back through its return value.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m02/repeat_demo
call 1
call 2
call 3
call 4
4 calls, 28 bytes, 600 ms
```

Four calls have three pauses between them, so 600 ms. Yours may show 601 or 602: Linux promises not to wake you early, but not to be exactly on time.

> **Common mistake:** Capturing everything by reference with `[&]`. It compiles, and you no longer see what the lambda depends on. When it is stored and called later, nobody notices that one of those variables is gone. Name what you capture.

> **On the bench:** Run it with a stopwatch from outside: `time ./build/m02/repeat_demo`. `real` is a little over 0.6 s, and `user` is close to zero. While the program sleeps, the processor is free, which keeps a small board cool.

## Check yourself

1. You add `int answer() { return 42; }` to a header. One program works. A second program made of two `.cpp` files, both including it, fails to link. What is missing?

<details><summary>Answer</summary><code>inline</code> before the function. <code>#pragma once</code> does not help here: it stops a second paste into the <em>same</em> source file, and these are two files.</details>

2. Which of these compiles: `pace::repeat(3, 1s, job)` or `pace::repeat(3, 1000, job)`?

<details><summary>Answer</summary>The first. One second converts to 1000 milliseconds. A bare <code>1000</code> has no unit, so the compiler refuses it.</details>

3. `int x = 5;` is a local variable of a function. The function stores a lambda in a `std::function` and returns it. Must the lambda capture `[x]` or `[&x]`?

<details><summary>Answer</summary><code>[x]</code>. The lambda then carries its own 5. With <code>[&amp;x]</code> it would refer to a variable that ended when the function returned.</details>

## Recap

- A header-only library needs `#pragma once`, `inline` and a namespace. `-I` tells the compiler where it is.
- A lambda is a function you can pass on, and its captures follow the ownership rules you know. `std::function` stores one.
- `std::chrono` puts the unit into the type. Use `steady_clock` to measure.

That is the whole toolbox. In the tutorial you build a temperature logger with it, and in the lab you write the first two headers of netkit.
