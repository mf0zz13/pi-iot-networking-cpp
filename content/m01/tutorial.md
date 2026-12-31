# Tutorial: cputemp, a thermometer for the Pi's own processor

You are going to build one small, useful program: `cputemp`. It reads the temperature of the Pi's processor, shows it once a second and keeps a log. It checks every call whose failure could cost you data or give you a wrong number, and says what went wrong and where.

You need an SSH session to the Pi and about 45 minutes. Nothing is wired: the sensor is inside the processor. Type the code instead of pasting it. Typing is slower, and that is when you notice things.

The circle is always the same: save in `nano` with Ctrl-O and Enter, leave with Ctrl-X, compile, run. If the program behaves as before your change, one of these steps is missing.

**Without a Pi in reach?** On any 64-bit Linux PC, make a stand-in sensor with `printf '48212\n' > /tmp/fake_temp` and use that path wherever the text names the sensor file. Like the real one, it must hold one whole number and a newline, and nothing else. From module 03 on, the course code has a built-in simulation, switched on with `NK_SIM=1`.

## Step 1: Meet the sensor

**Goal:** see the raw data before writing any code.

```sh
cat /sys/class/thermal/thermal_zone0/temp
```

```sh
strace -e trace=openat,read cat /sys/class/thermal/thermal_zone0/temp
```

**What you should see.** The first command prints a number such as `35537`. The second prints the trace, and near its end stand these lines. Your number is another one, because the sensor is measured anew:

```text
openat(AT_FDCWD, "/sys/class/thermal/thermal_zone0/temp", O_RDONLY) = 3
read(3, "36511\n", 262144)              = 6
36511
read(3, "", 262144)                     = 0
```

The `36511` on a line of its own is what `cat` prints. Trace and output share the screen.

**Why.** Three facts decide our design. The value is text, not a binary number. It ends with a newline. And it is tiny, so a small buffer will do. (`cat` offers a large one because it is built for large files.) Look at `cat`, too: it read a second time and got 0. It does not trust a short read to be the end.

## Step 2: Open it, or say why not

**Goal:** a program that opens the sensor and reports failure properly.

Go to your own folder from lesson 2, and create the file. `-p` means "no complaint if the folder exists already":

```text
pi@sentinel:~ $ mkdir -p ~/bench
pi@sentinel:~ $ cd ~/bench
pi@sentinel:~/bench $ nano cputemp.cpp
```

Type this:

```cpp
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#include <cstring>
#include <iostream>
#include <string>

// Prints "cputemp: NAME: reason" on standard error.
void complain(const std::string& name, int error) {
  std::cerr << "cputemp: " << name << ": " << std::strerror(error) << "\n";
}

int main() {
  const std::string sensor = "/sys/class/thermal/thermal_zone9/temp";
  const int fd = open(sensor.c_str(), O_RDONLY);
  if (fd < 0) {
    complain(sensor, errno);
    return 1;
  }
  std::cout << "opened as descriptor " << fd << "\n";
  close(fd);
  return 0;
}
```

**Run it.** This is the command that compiles from now on:

```sh
g++ -std=c++20 -Wall -Wextra -Wpedantic -g cputemp.cpp -o cputemp
```

It should print nothing. If it prints an `error:`, compare the line it names, and the one above it, with the text here. Most often a `;` or a `}` is missing. Then:

```text
pi@sentinel:~/bench $ ./cputemp
cputemp: /sys/class/thermal/thermal_zone9/temp: No such file or directory
pi@sentinel:~/bench $ echo $?
1
```

**Why.** The path is wrong on purpose: it says `thermal_zone9`. Test the failure first, while it is easy to cause. Now correct the 9 to a 0, compile again and run. You should see `opened as descriptor 3`.

The message has three parts: which program, which file, what reason. When several programs write to the same log, you will be glad of all three. `errno` is passed as an argument, which copies it before `complain` does anything else. The name is not copied: with `const std::string&`, the function reads the caller's own text, and `const` forbids it to change anything there.

## Step 3: Read the text and make it a number

**Goal:** turn six bytes into a temperature.

Add one include after `<cerrno>`:

```cpp
#include <charconv>  // std::from_chars
```

Put these two functions above `main`:

```cpp
// Turns the whole text into a number. False if there is anything else in it.
bool whole_number(const std::string& text, long& number) {
  const char* end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, number);
  return result.ec == std::errc{} && result.ptr == end;
}

// Reads the sensor file once. On success stores thousandths of a degree and returns true.
bool read_millidegrees(const std::string& path, long& millidegrees) {
  const int fd = open(path.c_str(), O_RDONLY);
  if (fd < 0) {
    complain(path, errno);
    return false;
  }
  char buffer[32];
  const ssize_t got = read(fd, buffer, sizeof buffer);
  const int error = errno;  // close() below may change errno
  close(fd);  // we only read, so a failure here loses nothing
  if (got < 0) {
    complain(path, error);
    return false;
  }
  std::string text(buffer, static_cast<std::size_t>(got));  // the bytes we got, no more
  const bool maybe_cut = text.size() == sizeof buffer;       // full: there may be more behind it
  if (!text.empty() && text.back() == '\n') text.pop_back();
  if (maybe_cut || !whole_number(text, millidegrees)) {
    std::cerr << "cputemp: " << path << ": not a whole number\n";
    return false;
  }
  return true;
}
```

**How does the number get out?** Both functions return only true or false: did it work? The number takes another way. In `long& number`, the `&` makes `number` a **reference**, another name for a variable that the caller already has. Follow one reading:

```text
main: long millidegrees = 0;
 |
 +-> read_millidegrees(sensor, millidegrees)
      |   its "millidegrees" is main's variable
      |
      +-> whole_number(text, millidegrees)
              its "number" is main's variable too
              from_chars writes 33589 into it

both return true, and main's variable holds 33589
```

Leave out one of the two `&`, and that function fills a copy of its own. The program still compiles without a warning, and prints `0 C`.

Don't mix this up with `uname(&info)` from lesson 2. There the `&` stands in a call, in front of a variable, and makes its address. A reference has its `&` in the function's parameter list, and the call shows only the name. Module 02 says more about references.

`auto` saves you from writing a type: the compiler takes it from the right side. Here that is a small struct with two members, `ec` and `ptr`.

Now replace `main`:

```cpp
int main() {
  const std::string sensor = "/sys/class/thermal/thermal_zone0/temp";
  long millidegrees = 0;
  if (!read_millidegrees(sensor, millidegrees)) return 1;
  std::cout << millidegrees / 1000.0 << " C\n";
  return 0;
}
```

**Run it.** Compile with the same command, then `./cputemp`:

```text
pi@sentinel:~/bench $ ./cputemp
33.589 C
```

**Why.** Four decisions are hiding in here.

- **One `read` is enough here, and only here.** The kernel builds the whole sensor text for one request, and six bytes fit easily in 32. For anything that can be longer than the buffer, or that arrives in pieces, you need a loop. The lab is about exactly that.
- **`errno` is saved before `close`.** We want to close the file in every case, and `close` could replace the reason.
- **The text gets exactly `got` characters.** `std::string text(buffer, got)` copies that many and no more. We don't add a `'\0'` to the buffer, so the bug from lesson 6 cannot happen.
- **The whole text must be a number.** `std::from_chars` takes the start and the end of a text and stops at the first character that does not belong to a number. It reports two things. `result.ec` is the error code, and `std::errc{}` means "no error". `result.ptr` is the place where it stopped. If you check only the first, a sensor file that holds `48.212` counts as a clean 48, and you print 0.048 °C. So we take the newline off and then insist that nothing is left over.

## Step 4: Watch it over time

**Goal:** `./cputemp 10` takes ten samples, one per second, and a third argument can name another sensor file.

Replace `main`:

```cpp
int main(int argc, char** argv) {
  long samples = 1;
  const bool count_ok = argc < 2 || whole_number(argv[1], samples);
  const std::string log_path = argc > 2 ? argv[2] : "";
  const std::string sensor = argc > 3 ? argv[3] : "/sys/class/thermal/thermal_zone0/temp";
  if (!count_ok || samples < 1 || argc > 4) {
    std::cerr << "usage: cputemp [SAMPLES [LOGFILE [SENSOR]]]\n";
    return 2;
  }

  for (long i = 1;; ++i) {
    long millidegrees = 0;
    if (!read_millidegrees(sensor, millidegrees)) return 1;
    std::cout << "sample " << i << ": " << millidegrees / 1000.0 << " C" << std::endl;
    if (!std::cout) {
      std::cerr << "cputemp: cannot write to standard output\n";
      return 1;
    }
    if (i == samples) return 0;  // no pause after the last one
    sleep(1);                    // seconds
  }
}
```

`log_path` is not used yet. It is for step 5.

**Run it on the bench.** Compile. Then open a second terminal window on your laptop and log in there too, so that you have two prompts. In the first, start `./cputemp 60`. In the second, give the Pi pointless work:

```sh
timeout 25 yes > /dev/null &
```

`yes` prints the letter y forever, `/dev/null` throws it away, and `timeout 25` ends it after 25 seconds. The `&` at the end means "in the background": the prompt comes back at once, after a line with a number. Each `yes` keeps one of the four cores busy, so start it four times, with up arrow and Enter.

These lines are from our run. The work began after sample 10 and ended with sample 36:

```text
sample 10: 33.102 C
sample 15: 36.024 C
sample 25: 36.998 C
sample 36: 38.459 C
sample 37: 35.05 C
sample 45: 31.641 C
```

The temperature climbs while the cores work, and sinks again afterwards. It also jumps up and down by a degree or two all the time. How warm yours gets depends on the room and on what cools the processor. This Pi stays cool; 20 degrees more would be no fault.

Then try three failures. `./cputemp 10x` must print the usage line. The next one sends the output to the pretend full disk from lesson 5:

```text
pi@sentinel:~/bench $ ./cputemp > /dev/full
cputemp: cannot write to standard output
pi@sentinel:~/bench $ echo $?
1
```

For the last one, make a false sensor. The `""` stands in for the log file, which comes in step 5:

```text
pi@sentinel:~/bench $ printf '48.212\n' > /tmp/odd_temp
pi@sentinel:~/bench $ ./cputemp 1 "" /tmp/odd_temp
cputemp: /tmp/odd_temp: not a whole number
```

There is a 48 at the start of that text, and `cputemp` refuses it all the same. **Remember:** no value is better than a wrong one that looks fine.

**Why.** `whole_number` reads the count too, so `hello` and `10x` both end in the usage message with exit code 2. (Later modules sometimes use the shorter `std::atoi`. It takes `10x` for 10 and gives 0 for `hello`, so it is only good enough where that does no harm.)

`std::cout` does not complain when it fails; you have to ask. `std::endl` hands the line to the kernel, and `if (!std::cout)` asks whether that worked. Without this check, a full disk would leave you with an empty file and exit code 0.

We open the file again for every sample, because each fresh read makes the kernel ask the sensor again. And `sleep(1)` hands the processor back to Linux for a second. An empty loop that waits would keep a core busy, and would heat the thing we are measuring.

> **Pi 4B limit:** From 80 °C the Pi 4B slows its own processor down to protect itself. A device in a closed box can get there. That is a good reason for it to know its own temperature.

## Step 5: Keep a log

**Goal:** a second argument names a file, and every sample is added to its end.

Put this function above `main`:

```cpp
// Adds one line to the end of the log, creating the file the first time.
bool append_line(const std::string& path, const std::string& line) {
  const int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_APPEND, 0644);
  if (fd < 0) {
    complain(path, errno);
    return false;
  }
  const ssize_t put = write(fd, line.data(), line.size());
  const int write_error = errno;
  const int closed = close(fd);  // a write that failed late can show up here
  const int close_error = errno;
  if (put < 0) {
    complain(path, write_error);
    return false;
  }
  if (static_cast<std::size_t>(put) != line.size()) {
    std::cerr << "cputemp: " << path << ": line was cut short\n";
    return false;
  }
  if (closed < 0) {
    complain(path, close_error);
    return false;
  }
  return true;
}
```

In `main`, add this above the line `if (i == samples) return 0;`:

```cpp
    if (!log_path.empty()) {
      const std::string line = std::to_string(i) + "," + std::to_string(millidegrees) + "\n";
      if (!append_line(log_path, line)) return 1;
    }
```

**Run it** twice, so that you can see the second run add to the first:

```text
pi@sentinel:~/bench $ ./cputemp 2 /tmp/temps.csv
sample 1: 31.641 C
sample 2: 31.154 C
pi@sentinel:~/bench $ ./cputemp 2 /tmp/temps.csv
sample 1: 31.154 C
sample 2: 31.641 C
pi@sentinel:~/bench $ cat /tmp/temps.csv
1,31641
2,31154
1,31154
2,31641
```

The first number is that of the sample, and it starts again at 1 in every run.

Then make it fail:

```text
pi@sentinel:~/bench $ ./cputemp 1 /dev/full
sample 1: 32.128 C
cputemp: /dev/full: No space left on device
```

**Why.** `open` takes three flags here, joined with `|`:

| Flag | Meaning |
|---|---|
| `O_WRONLY` | open for writing only |
| `O_CREAT` | create the file if it is missing |
| `O_APPEND` | every write goes to the end |

`0644` is only used when the file is created. It says who may use it: the owner may read and write, everyone else may only read.

`append_line` treats a short write as a failure, and says so. For one short log line that is honest and good enough. A program that must deliver every byte has to carry on writing instead.

This time the answer of `close` counts. Some file systems accept your bytes first and store them later, and `close` can be the first call that hears of a failure. For the sensor we ignored it, because a file that we only read has nothing left to lose. If `write` has failed already, its reason is the one to report. And never call `close` a second time after a failure: the number may be free already, and belong to another file.

**Check where your log lives** before you let a program write every second:

```text
pi@sentinel:~/bench $ findmnt /tmp
TARGET SOURCE FSTYPE OPTIONS
/tmp   tmpfs  tmpfs  rw,nosuid,nodev,…
```

`tmpfs` is Linux's name for a file system that is kept in memory, without a disk behind it. If nothing is printed, `/tmp` is an ordinary folder on the card.

> **Pi 4B limit:** A microSD card wears out with every write. In a `tmpfs` the log stays in memory, and the price is that a restart empties it. (Only when memory runs short can Linux move parts of it to the card.) In `~/bench` it would be the other way round. Module 20 designs a log that survives a restart without wearing out the card.

## Step 6: A build file, and a last inspection

**Goal:** build with CMake, then check the finished program with the tools from lessons 4 and 6.

Create `CMakeLists.txt` next to your source:

```text
cmake_minimum_required(VERSION 3.16)
project(bench CXX)
set(CMAKE_CXX_STANDARD 20)
add_executable(cputemp cputemp.cpp)
target_compile_options(cputemp PRIVATE -Wall -Wextra -Wpedantic -g)
```

```text
pi@sentinel:~/bench $ cmake -S . -B build
pi@sentinel:~/bench $ cmake --build build
```

The program is now `./build/cputemp`. Record its calls:

```text
$ strace -e trace=openat,close -o trace.txt ./build/cputemp 2 /tmp/temps.csv
$ tail -9 trace.txt
```

**What you should see:**

```text
openat(AT_FDCWD, "/sys/class/thermal/thermal_zone0/temp", O_RDONLY) = 3
close(3)                                = 0
openat(AT_FDCWD, "/tmp/temps.csv", O_WRONLY|O_CREAT|O_APPEND, 0644) = 3
close(3)                                = 0
openat(AT_FDCWD, "/sys/class/thermal/thermal_zone0/temp", O_RDONLY) = 3
close(3)                                = 0
openat(AT_FDCWD, "/tmp/temps.csv", O_WRONLY|O_CREAT|O_APPEND, 0644) = 3
close(3)                                = 0
+++ exited with 0 +++
```

**Why.** Every `openat` has its `close`, and the descriptor is 3 every time. If the numbers climbed to 4, 5, 6, you would have found a leak. A device that leaks one descriptor per second reaches the usual limit of 1024 in about 17 minutes, and then nothing opens any more.

Finish with both checkers from lesson 6. UBSan is compiled in, and Valgrind goes in front. For a lab, `SAN=1 ./check.sh` does these two things for you:

```text
$ g++ -std=c++20 -Wall -Wextra -Wpedantic -g -fsanitize=undefined \
    cputemp.cpp -o cputemp_san
$ valgrind -q --leak-check=full ./cputemp_san 2 /tmp/temps.csv
sample 1: 33.102 C
sample 2: 31.641 C
```

It takes a moment longer to start. You see the two samples and nothing else, so this run was clean.

## What you built

A program that reads hardware, checks the answers that matter, names its errors and cleans up after itself. The finished version is in `~/course/code/m01-pi-bench/tutorial/cputemp.cpp`, if you want to compare.

The program got away with single calls to `read` and `write` because its data is tiny. In the lab the data can be any size and can arrive in any number of pieces.

You are still in `~/bench`. The lab starts in the course folder again:

```sh
cd ~/course/code
```
