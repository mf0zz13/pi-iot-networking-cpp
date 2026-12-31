# Tutorial: templog, a temperature logger that cleans up after itself

In module 01 you built `cputemp`, with raw calls, an `if` after each one, and every `close` written by hand. Now you build its successor with the tools of this module. `templog` reads the temperature once a second, shows it, and appends it to a log. Every failure that a call reports ends up in a single `catch`.

You need an SSH session to the Pi and about 45 minutes. Nothing is wired; the sensor is the one inside the processor, and the breadboard comes out in module 03. Type the code into one file, step by step:

```text
pi@sentinel:~ $ mkdir -p ~/bench
pi@sentinel:~ $ cd ~/bench
pi@sentinel:~/bench $ nano templog.cpp
```

After **every** change, save and compile again with this line. It should print nothing:

```sh
g++ -std=c++20 -Wall -Wextra -Wpedantic -g templog.cpp -o templog
```

If the program behaves as before your change, you left this out. The finished version is `~/course/code/m02-systems-cpp/tutorial/templog.cpp`, in case you get lost.

**Without a Pi in reach?** On any 64-bit Linux PC, make a stand-in sensor with `echo 48200 > fake_temp`, and use `fake_temp` wherever the text names the sensor file. From module 03 on, the course code has a built-in simulation, switched on with `NK_SIM=1`.

## Step 1: A file that closes itself

**Goal:** a class that owns one open file, and a function that uses it.

Start with all the headers for the whole tutorial, then the class:

```cpp
#include <fcntl.h>
#include <unistd.h>
#include <array>
#include <cerrno>
#include <chrono>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

class OpenFile {
 public:
  OpenFile(const std::string& path, int flags) : fd_(open(path.c_str(), flags, 0644)) {
    if (fd_ < 0) {
      const int error = errno;  // save it before the text is built
      throw std::system_error(error, std::generic_category(), "open " + path);
    }
  }
  ~OpenFile() {
    if (fd_ >= 0) close(fd_);
  }
  OpenFile(const OpenFile&) = delete;
  OpenFile& operator=(const OpenFile&) = delete;

  int fd() const { return fd_; }

 private:
  int fd_;
};

std::string read_text(const std::string& path) {
  const OpenFile file(path, O_RDONLY);
  std::array<char, 64> buffer{};
  const ssize_t got = read(file.fd(), buffer.data(), buffer.size());
  if (got < 0) throw std::system_error(errno, std::generic_category(), "read sensor");
  const std::size_t size = static_cast<std::size_t>(got);
  if (size == buffer.size()) throw std::runtime_error(path + ": too long for a sensor");
  return std::string(buffer.data(), size);
}

const std::string sensor_path = "/sys/class/thermal/thermal_zone9/temp";

int main() {
  try {
    const std::string text = read_text(sensor_path);
    std::cout << "raw text: " << text;
  } catch (const std::exception& e) {
    std::cerr << "templog: " << e.what() << "\n";
    return 1;
  }
  return 0;
}
```

The path is wrong on purpose: there is no `thermal_zone9`. Compile and run:

```text
pi@sentinel:~/bench $ ./templog
templog: open /sys/class/thermal/thermal_zone9/temp: No such file or directory
```

Now change the 9 into a 0, compile again, and run it:

```text
pi@sentinel:~/bench $ ./templog
raw text: 36024
```

**Why.** `read_text` can be left in four ways: three `throw`s, one of them inside the constructor of `OpenFile`, and one normal return. It has no `close`. Where the file was opened, the destructor of `file` closes it. Where it was not, there is nothing to close.

Look at the constructor. If `open` fails, it throws. So an `OpenFile` either has an open file or doesn't exist, and nobody who holds one has to ask "did it work?".

As in `cputemp`, one `read` is enough for a sensor, because the kernel builds the whole text for one request. If the buffer is full, there may be more behind it, so we refuse.

`OpenFile` has deleted copies and no move functions. For this program that is enough. If you catch yourself wishing you could hand one on to another owner, keep the thought for the lab.

## Step 2: Text that may not be a number

**Goal:** turn `"36024\n"` into a number, or into nothing.

You have a library for that since lesson 8. Installing a header-only library means putting its file where the compiler finds it, and the folder of your program will do. Fetch the one from lesson 9 as well:

```text
$ cp ~/course/code/m02-systems-cpp/demos/numbers.hpp .
$ cp ~/course/code/m02-systems-cpp/demos/repeat.hpp .
```

Below the other includes, add:

```cpp
#include "numbers.hpp"
#include "repeat.hpp"
```

Replace `main`:

```cpp
int main() {
  try {
    const auto millidegrees = numbers::parse(numbers::trim(read_text(sensor_path)));
    if (millidegrees) {
      std::cout << *millidegrees / 1000.0 << " C\n";
    } else {
      std::cout << "unreadable value\n";
    }
  } catch (const std::exception& e) {
    std::cerr << "templog: " << e.what() << "\n";
    return 1;
  }
  return 0;
}
```

```text
pi@sentinel:~/bench $ ./templog
36.024 C
```

**Why.** Two different things can go wrong here, and they get different tools. A sensor file that can't be opened is a failure: exception. A text that is no number is a possible answer: `std::optional`.

Stop for a moment at `numbers::trim(read_text(sensor_path))`. `read_text` returns a string without a name, and `trim` returns a view into it. Does that view dangle? No. An unnamed object lives until the end of the whole statement, and by then `parse` has turned the view into a number. But if you wrote `std::string_view text = numbers::trim(read_text(sensor_path));` and used `text` on the next line, *that* would dangle.

## Step 3: Once a second

**Goal:** repeat the measurement at a steady pace.

Change the `try` block in `main`, and leave the `catch` below it as it is:

```cpp
  try {
    pace::repeat(5, 1s, [](int i) {
      const auto millidegrees = numbers::parse(numbers::trim(read_text(sensor_path)));
      if (!millidegrees) return false;
      std::cout << i << ": " << *millidegrees / 1000.0 << " C" << std::endl;
      return true;
    });
  }
```

For the `1s`, make this the first line of `main`:

```cpp
  using namespace std::chrono_literals;
```

Compile, and run it. One line appears per second:

```text
pi@sentinel:~/bench $ ./templog
1: 36.998 C
2: 35.05 C
3: 36.024 C
4: 35.05 C
5: 34.076 C
```

**Why.** `repeat` does the timing and your lambda does the work. Neither knows the inside of the other. The brackets are empty, because the lambda needs nothing from `main`: `sensor_path` stands outside every function, and such names need no capture.

What happens if `read_text` throws inside the lambda? The exception leaves the lambda, then `repeat`, and arrives at the `catch` in `main`. `repeat` contains no code for that, and needs none.

## Step 4: Give the log to a recorder

**Goal:** keep the readings in a file, if the user names one.

The log may exist or not. If it does, it belongs to the object that writes to it. That is a job for `std::unique_ptr`: empty, or the only owner. Put this above `main`:

```cpp
void write_all(int fd, std::string_view text) {
  while (!text.empty()) {
    const ssize_t put = write(fd, text.data(), text.size());
    if (put < 0) throw std::system_error(errno, std::generic_category(), "write log");
    text.remove_prefix(static_cast<std::size_t>(put));
  }
}

class Recorder {
 public:
  // An empty `log` means: only show the readings on the screen.
  Recorder(const std::string& sensor_path, std::unique_ptr<OpenFile> log)
      : sensor_path_(sensor_path), log_(std::move(log)) {}

  void sample() {
    const std::string text = read_text(sensor_path_);
    const auto since_start = std::chrono::steady_clock::now() - start_;
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(since_start).count();
    const auto millidegrees = numbers::parse(numbers::trim(text));
    if (millidegrees) {
      std::cout << ms << " ms: " << *millidegrees / 1000.0 << " C" << std::endl;
    } else {
      std::cout << ms << " ms: unreadable value, skipped" << std::endl;
    }
    if (log_ && millidegrees) {
      write_all(log_->fd(), std::to_string(ms) + "," + std::to_string(*millidegrees) + "\n");
    }
  }

 private:
  std::string sensor_path_;
  std::unique_ptr<OpenFile> log_;
  std::chrono::steady_clock::time_point start_ = std::chrono::steady_clock::now();
};
```

A log needs a time, so each line now starts with the milliseconds since the start, not with the number of the call. We don't use the date, because the Pi's date may be wrong after power-up. In the file, the second column is the sensor's own whole number, in thousandths of a degree.

The last line of the class holds that start. `steady_clock::now()` returns an instant, and `std::chrono::steady_clock::time_point` is the type of an instant (lesson 9). A member with `= …` behind it gets this value when the object is made. So `start_` is the moment in which the recorder begins, and `now() - start_` in `sample()` is the time since then.

Delete the line with `const std::string sensor_path`. The path becomes an argument with a default value. This is the new `main`:

```cpp
int main(int argc, char** argv) {
  using namespace std::chrono_literals;
  const std::optional<std::int32_t> samples = argc > 1 ? numbers::parse(argv[1]) : 5;
  if (argc > 4 || !samples || *samples < 1) {
    std::cerr << "usage: templog [SAMPLES [LOGFILE [SENSOR]]]\n";
    return 2;
  }
  const std::string log_path = argc > 2 ? argv[2] : "";
  const std::string sensor = argc > 3 ? argv[3] : "/sys/class/thermal/thermal_zone0/temp";

  try {
    std::unique_ptr<OpenFile> log;
    if (!log_path.empty()) {
      log = std::make_unique<OpenFile>(log_path, O_WRONLY | O_CREAT | O_APPEND);
    }
    Recorder recorder(sensor, std::move(log));
    pace::repeat(*samples, 1s, [&recorder](int) {
      recorder.sample();
      return true;
    });
  } catch (const std::exception& e) {
    std::cerr << "templog: " << e.what() << "\n";
    return 1;
  }
  return 0;
}
```

```text
pi@sentinel:~/bench $ ./templog 3 log.csv
0 ms: 36.511 C
1000 ms: 35.05 C
2000 ms: 36.511 C
pi@sentinel:~/bench $ cat log.csv
0,36511
1000,35050
2000,36511
```

A second run adds its lines below, because of `O_APPEND`, and its time counts from its own start again. The first number of a run is usually 0. It can be a few milliseconds, because the sensor is read before `sample()` looks at the clock.

**Why.** Follow the owner of the log through the program:

```text
make_unique<OpenFile>(...)    a new object on the heap
  -> log                      owned by main's variable
  -> std::move(log)           main allows the taking
  -> parameter of Recorder    has taken it: main's log is empty
  -> log_(std::move(log))     owned by the recorder
```

There are two moves, and both are necessary. In the constructor `log` has a name, and C++ takes nothing from an object with a name unless you allow it.

Why the detour over the heap? `OpenFile` has no move functions, so the object itself can't travel. The `unique_ptr` that points to it can.

`Recorder` has no destructor, no deleted copies and no move functions. When it ends, its member `log_` ends, and that closes the file. A `unique_ptr` can't be copied, so a `Recorder` can't either. You wrote these rules once, in `OpenFile`, and everything built from it inherits them.

`write_all` is module 01's loop, with a view in place of a pointer and a size. `remove_prefix` cuts off what the kernel has accepted.

## Step 5: Failures that come late

**Goal:** a write or a `close` that fails is reported.

Try the pretend full disk from module 01, first as the log, then as the screen:

```text
pi@sentinel:~/bench $ ./templog 1 /dev/full
0 ms: 36.511 C
templog: write log: No space left on device
pi@sentinel:~/bench $ ./templog 1 > /dev/full
pi@sentinel:~/bench $ echo $?
0
```

The first answer is right. The second is a lie: the reading was lost, and the program reports success. As in `cputemp`, `std::cout` has to be asked. Add this line to `sample()`, above `if (log_ && millidegrees)`:

```cpp
    if (!std::cout) throw std::runtime_error("cannot write to standard output");
```

There is a second quiet place. Some file systems store your bytes late, and then `close` is the first call that hears of a failure. Our `close` is in a destructor, which must not throw. So give `OpenFile` a function that closes **before** the end, and can complain. Put it below `fd()`:

```cpp
  // Closes now and reports a failure, which the destructor cannot do.
  void finish() {
    const int old = std::exchange(fd_, -1);  // whatever close() says, the number is gone
    if (close(old) < 0) throw std::system_error(errno, std::generic_category(), "close log");
  }
```

The recorder passes it on. Put this below `sample()`:

```cpp
  // Closes the log. Call it after the last sample, to hear of a late failure.
  void finish() {
    if (log_) log_->finish();
  }
```

And in `main`, after the closing `});` of `pace::repeat`:

```cpp
    recorder.finish();
```

Compile, and ask again:

```text
pi@sentinel:~/bench $ ./templog 1 > /dev/full
templog: cannot write to standard output
pi@sentinel:~/bench $ echo $?
1
```

A `close` that fails is hard to come by. `strace` can fake one. With `inject` it answers in place of the kernel, here at the seventh `close`, which on our Pi is the one of the log:

```text
$ echo 48200 > fake_temp
$ strace -e trace=close -e inject=close:error=EIO:when=7 \
    ./templog 1 log.csv fake_temp
…
0 ms: 48.2 C
close(3)            = -1 EIO (Input/output error) (INJECTED)
templog: close log: Input/output error
+++ exited with 1 +++
```

(If it hits another `close` on yours, try 6 or 8.)

**Why.** `finish` empties the object **before** it looks at the answer. So the destructor, which still runs afterwards, finds -1 and does nothing. The trace shows it: `close(3)` stands there **once**, although it failed. Without that, a failed `close` would be followed by a second one with a stale number.

The destructor remains the safety net for every way out that you did not plan. `finish` is for the one way that you did plan, where a failure must be heard.

## Step 6: Break it

**Goal:** see that the log is closed even when everything goes wrong.

You need two terminals, so log in to the Pi a second time. In the first one, start a longer run on the stand-in sensor:

```text
pi@sentinel:~/bench $ echo 48200 > fake_temp
pi@sentinel:~/bench $ ./templog 20 log.csv fake_temp
```

In the second one, first damage the sensor's text, then remove the sensor:

```text
pi@sentinel:~ $ cd ~/bench
pi@sentinel:~/bench $ echo oops > fake_temp
pi@sentinel:~/bench $ rm fake_temp
```

The first terminal shows something like this. How many lines of each kind you get depends on how fast you type:

```text
0 ms: 48.2 C
1000 ms: 48.2 C
2000 ms: 48.2 C
3000 ms: unreadable value, skipped
4000 ms: unreadable value, skipped
templog: open fake_temp: No such file or directory
```

`echo $?` prints 1. The odd readings were skipped: they are on the screen, and `log.csv` has no line for them. The missing sensor ended the program with a reason. That is the difference between "nothing" as an ordinary answer and a failure. Was the log closed? Ask `strace`, now that the sensor is gone:

```text
$ strace -e trace=openat,close ./templog 1 log.csv fake_temp
…
openat(AT_FDCWD, "log.csv", O_WRONLY|O_CREAT|O_APPEND, 0644) = 3
openat(AT_FDCWD, "fake_temp", O_RDONLY) = -1 ENOENT (No such file or directory)
close(3)                                = 0
templog: open fake_temp: No such file or directory
+++ exited with 1 +++
```

**Why.** The log is descriptor 3. The sensor can't be opened, an exception is thrown, and the recorder ends on the way to the `catch`. So `close(3)` comes *before* the message. `recorder.finish()` was never reached, and you did not write a line of code for this case. The order follows from who owns what.

## Step 7: On the bench

**Goal:** look at the running logger from outside, on the real sensor.

Start a longer run in the first terminal: `./templog 60 log.csv`. (On a PC, step 6 has removed your stand-in sensor. Make it again with `echo 48200 > fake_temp`, and start `./templog 60 log.csv fake_temp`.) In the second one, ask the kernel which files the process has open. `pgrep -n` prints the process number of the newest program with this name, and the shell puts it into the command:

```text
pi@sentinel:~ $ ls -l /proc/$(pgrep -n templog)/fd
```

You see the numbers 0, 1 and 2, which lead to your terminal, and 3, which leads to `/home/pi/bench/log.csv`. The sensor is almost never in the list. `read_text` opens it anew for every reading, so it is open for a tiny part of each second. Repeat the command a few times during the run: the list doesn't grow. That is the picture of a program that can run for months.

> **Pi 4B limit:** Each line of the log is a write to the microSD card, and cards wear out with writing. One short line a second for a minute is no problem. For a device that runs for years it is one, and module 20 deals with it.

## What you built

- One class owns a descriptor. Everything above it is free of `close`.
- One `catch` turns every exception into a message with a reason. One way out doesn't pass through it: if the program that reads your output goes away, as in `./templog 5 | true`, Linux ends `templog` inside `write`, without a message. You met that with `picat` in module 01.
- The log's ownership travels from `main` into the recorder, and you can point at each handover.

`OpenFile` has two weak spots. It only knows how to *open files*, but descriptors come from many other calls. And it can't be moved without a detour over the heap. In the lab you write the type that solves both. It starts in the course folder:

```sh
cd ~/course/code
```
