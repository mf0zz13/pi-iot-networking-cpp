# Tutorial: templog, a temperature logger that cleans up after itself

In module 01 you read the Pi's temperature with raw calls and closed every descriptor by hand. Now you build a logger with the tools of this module. It reads the temperature once a second, shows it, and appends it to a log file. It has no `close` outside one destructor, and one single `catch`.

You need an SSH session to the Pi and about 40 minutes. Nothing is wired yet; the sensor is the one inside the processor. The breadboard comes out in module 03. Type the code, step by step, into one file:

```text
pi@sentinel:~ $ mkdir -p ~/bench
pi@sentinel:~ $ cd ~/bench
pi@sentinel:~/bench $ nano templog.cpp
```

The finished program is `m02-systems-cpp/tutorial/templog.cpp`, in case you get lost.

**No Pi within reach?** On any 64-bit Linux PC, make a stand-in sensor with `echo 48200 > fake_temp`, and write `"fake_temp"` wherever the code names the real sensor file. The course's built-in simulation, `NK_SIM=1`, starts in module 03.

## Step 1: A file that closes itself

**Goal:** a class that owns one open file, and a function that uses it.

Start with all the headers for the whole tutorial, then the class:

```cpp
#include <fcntl.h>
#include <unistd.h>
#include <array>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

class OpenFile {
 public:
  OpenFile(const std::string& path, int flags) : fd_(open(path.c_str(), flags, 0644)) {
    if (fd_ < 0) throw std::system_error(errno, std::generic_category(), "open " + path);
  }
  ~OpenFile() { close(fd_); }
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
  if (got < 0) throw std::system_error(errno, std::generic_category(), "read " + path);
  return std::string(buffer.data(), static_cast<std::size_t>(got));
}

const std::string kSensor = "/sys/class/thermal/thermal_zone9/temp";

int main() {
  try {
    const std::string text = read_text(kSensor);
    std::cout << "raw text: " << text;
  } catch (const std::system_error& e) {
    std::cerr << "templog: " << e.what() << "\n";
    return 1;
  }
  return 0;
}
```

The path in `main` is wrong on purpose: there is no `thermal_zone9`. Compile and run:

```text
$ g++ -std=c++20 -Wall -Wextra -Wpedantic -g templog.cpp -o templog
$ ./templog
templog: open /sys/class/thermal/thermal_zone9/temp: No such file or directory
```

Now change the 9 into 0 and run it again. Expected on the Pi: `raw text: 48212`, or a number near it.

**Why.** `read_text` has two places that can throw and one normal return. It has no `close`, and it needs none: `file` is a local variable, so all three ways out pass its destructor.

Look at the constructor. If `open` fails, it throws. An `OpenFile` therefore either owns an open file or does not exist. Nobody who holds one needs to ask "did it work?". And because the destructor does not run for an object that was never finished, `close(-1)` cannot happen.

`OpenFile` has deleted copies and no move functions. For this program that is enough. If you catch yourself wishing you could return one from a function, keep the thought for the lab.

## Step 2: Text that may not be a number

**Goal:** turn `"48212\n"` into an `int`, or into nothing.

Add this below `read_text`:

```cpp
std::optional<int> parse_int(std::string_view text) {
  if (!text.empty() && text.back() == '\n') text.remove_suffix(1);
  int value = 0;
  const char* end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, value);
  if (result.ec != std::errc{} || result.ptr != end) return std::nullopt;
  return value;
}
```

and replace `main`:

```cpp
int main() {
  try {
    const std::optional<int> millidegrees = parse_int(read_text(kSensor));
    if (millidegrees) {
      std::cout << *millidegrees / 1000.0 << " C\n";
    } else {
      std::cout << "unreadable value\n";
    }
  } catch (const std::system_error& e) {
    std::cerr << "templog: " << e.what() << "\n";
    return 1;
  }
  return 0;
}
```

```text
$ g++ -std=c++20 -Wall -Wextra -Wpedantic -g templog.cpp -o templog
$ ./templog
```

Expected on the Pi: `48.212 C`, or something near it.

**Why.** Two different things can go wrong here, and they get different tools. A sensor file that does not open is a failure: exception. A text that is not a number is a possible answer: `std::optional`.

Stop for a moment at `parse_int(read_text(kSensor))`. `read_text` returns a `std::string` without a name, and `parse_int` takes a view of it. Is that a dangling view? No. An unnamed object lives until the end of the whole statement, and `parse_int` is finished by then. It returns a number, not a view. If you wrote `std::string_view text = read_text(kSensor);` and used `text` on the next line, *that* would dangle.

## Step 3: Once a second

**Goal:** repeat the measurement at a steady pace, with the library from lesson 5.

Installing a header-only library means putting its header where the compiler finds it. Next to your program is fine:

```text
$ cp ~/course/code/m02-systems-cpp/demos/repeat.hpp .
```

Add `#include "repeat.hpp"` below the other includes. Quotation marks make the compiler look in your own folder first. Then change the `try` block in `main`, and leave the `catch` below it as it is:

```cpp
  try {
    pace::repeat(5, 1s, [](int i) {
      const std::optional<int> millidegrees = parse_int(read_text(kSensor));
      if (!millidegrees) return false;
      std::cout << i << ": " << *millidegrees / 1000.0 << " C" << std::endl;
      return true;
    });
  }
```

Add `using namespace std::chrono_literals;` as the first line of `main`, for the `1s`. Run it. Expected on the Pi: five lines like these, one per second.

```text
1: 48.212 C
2: 47.725 C
```

The number in front is `i`, the number of the call. `repeat` counts from 1.

**Why.** `repeat` does the timing and your lambda does the work. Neither knows the inside of the other. The brackets are empty because the lambda needs nothing from `main`: `kSensor` is a constant outside every function, and those need no capture.

What happens if `read_text` throws inside the lambda? The exception leaves the lambda, then `repeat`, then arrives at the `catch` in `main`. `repeat` contains no code for that, and needs none.

> **Pi 4B limit:** We use `sleep_until` with `steady_clock` inside `repeat` for a reason you can test: start the logger right after switching the Pi on. When the network corrects the date, a stopwatch does not notice.

## Step 4: Give the log to a recorder

**Goal:** keep the readings in a file, if the user names one.

The log is optional. If it exists, it belongs to the object that writes to it. That is a job for `std::unique_ptr`: empty, or the single owner. Add this above `main`:

```cpp
void write_all(int fd, std::string_view text) {
  while (!text.empty()) {
    const ssize_t put = write(fd, text.data(), text.size());
    if (put < 0) throw std::system_error(errno, std::generic_category(), "write");
    text.remove_prefix(static_cast<std::size_t>(put));
  }
}

class Recorder {
 public:
  // An empty `log` means: only show the readings on the screen.
  Recorder(std::string sensor_path, std::unique_ptr<OpenFile> log)
      : sensor_path_(std::move(sensor_path)), log_(std::move(log)) {}

  void sample() {
    const std::optional<int> millidegrees = parse_int(read_text(sensor_path_));
    if (!millidegrees) {
      std::cout << "unreadable value, skipped" << std::endl;
      return;
    }
    const auto since_start = std::chrono::steady_clock::now() - start_;
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(since_start).count();
    std::cout << ms << " ms: " << *millidegrees / 1000.0 << " C" << std::endl;
    if (log_) {
      write_all(log_->fd(), std::to_string(ms) + "," + std::to_string(*millidegrees) + "\n");
    }
  }

 private:
  std::string sensor_path_;
  std::unique_ptr<OpenFile> log_;
  std::chrono::steady_clock::time_point start_ = std::chrono::steady_clock::now();
};
```

The recorder no longer prints the number of the call. A log needs a time, so each line now starts with the milliseconds since the start. We do not use the date, because the Pi's date may be wrong after power-up. In the file, the second column is the sensor's own whole number, in thousandths of a degree.

Now the final `main`. Delete the constant `kSensor`; the path is now an argument with a default value.

```cpp
int main(int argc, char** argv) {
  using namespace std::chrono_literals;
  const std::optional<int> samples = argc > 1 ? parse_int(argv[1]) : 5;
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
  } catch (const std::system_error& e) {
    std::cerr << "templog: " << e.what() << "\n";
    return 1;
  }
  return 0;
}
```

In this run, and in the next step, the sensor is a stand-in file:

```text
$ g++ -std=c++20 -Wall -Wextra -Wpedantic -g templog.cpp -o templog
$ echo 48200 > fake_temp
$ ./templog 3 log.csv fake_temp
0 ms: 48.2 C
1000 ms: 48.2 C
2000 ms: 48.2 C
$ cat log.csv
0,48200
1000,48200
2000,48200
```

Then use the real sensor by leaving the third argument out: `./templog 3 log.csv`. The new lines are added below the old ones, because of `O_APPEND`.

**Why.** Follow the log file's owner through the program:

```text
make_unique<OpenFile>(...)    a new object on the heap
  -> log                      owned by main's variable
  -> std::move(log)           main lets go: log is empty now
  -> parameter of Recorder    owned for a moment
  -> log_(std::move(log))     owned by the recorder
```

Why the detour over the heap? `OpenFile` has no move functions, so the object itself cannot travel. The `unique_ptr` that points to it can.

There are two moves, and both are necessary. Inside the constructor `log` has a name, and C++ takes nothing from an object with a name unless you allow it. (The one exception you know from lesson 3: a local variable in a `return`.)

`Recorder` has no destructor, no deleted copies and no move functions. Its member `log_` closes the file when the recorder ends. Because a `unique_ptr` cannot be copied, neither can a `Recorder`. You wrote those rules once, in `OpenFile`, and everything built from it inherits them.

`write_all` is the loop from module 01 with a `std::string_view` in place of a pointer and a size. `remove_prefix` cuts off what the kernel has accepted.

## Step 5: Break it

**Goal:** see each kind of failure, and see that the log is closed anyway.

You need two terminals, so log in to the Pi a second time. In the first one, start a longer run:

```text
$ ./templog 20 log.csv fake_temp
```

In the second one, first damage the sensor's text, then remove the sensor:

```text
pi@sentinel:~ $ cd ~/bench
pi@sentinel:~/bench $ echo oops > fake_temp
pi@sentinel:~/bench $ rm fake_temp
```

The first terminal shows something like this. How many lines of each kind you get depends on your typing speed:

```text
0 ms: 48.2 C
1000 ms: 48.2 C
2000 ms: 48.2 C
unreadable value, skipped
unreadable value, skipped
templog: open fake_temp: No such file or directory
```

`echo $?` prints 1. The odd reading was skipped, and the missing sensor ended the program with a reason.

Was the log closed? Ask `strace`:

```text
$ strace -e trace=openat,close ./templog 1 log.csv fake_temp
...
openat(AT_FDCWD, "log.csv", O_WRONLY|O_CREAT|O_APPEND, 0644) = 3
openat(AT_FDCWD, "fake_temp", O_RDONLY) = -1 ENOENT (No such file or directory)
close(3)                                = 0
templog: open fake_temp: No such file or directory
+++ exited with 1 +++
```

The log is descriptor 3. The sensor cannot be opened, an exception is thrown, and the recorder is destroyed on the way to `catch`. `close(3)` comes *before* the message is written.

**Why.** You did not write a line of code for this case. The order follows from who owns what.

## Step 6: On the bench

**Goal:** look at the running logger from outside, on the real sensor.

Start a longer run in the first terminal: `./templog 60 log.csv`. In the second one, ask the kernel which files the process has open. `pgrep` prints the process number of a program by name, and the shell puts the output of `$(…)` into the command:

```text
pi@sentinel:~ $ ls -l /proc/$(pgrep templog)/fd
```

Expected on the Pi: descriptors 0, 1 and 2 lead to your terminal, and 3 leads to `/home/pi/bench/log.csv`. The sensor is almost never in the list. `read_text` opens it anew for every reading, so it is open for a fraction of a millisecond, once a second. Repeat the command a few times during the run: the list does not grow. That is the picture of a program that can run for months.

> **Pi 4B limit:** Each line in the log is a write to the microSD card, and cards wear out with writing. One short line a second for a minute is no problem. For a device that runs for years it is one, and module 20 deals with it.

## What you built

- One class owns a descriptor. Everything above it is free of `close`.
- One `catch` turns every failed system call into a message with a reason.
- The log's ownership travels from `main` into the recorder, and you can point at each handover.

`OpenFile` has a weak spot. It knows only how to open files, but descriptors come from many other calls, and it cannot be moved without a detour over the heap. In the lab you write the type that solves both.
