# Lab walkthrough: picat

Your version does not have to look like this one. If `./check.sh 01` passes with and without `SAN=1`, that is strong evidence that it works. It is no proof: tests only try the cases that somebody thought of. So check your version against the requirements too, and compare the decisions, not the spelling. The full reference solution is in `m01-pi-bench/lab/solution/picat.cpp`.

We follow the TODO numbers, which is also the order of testing.

## The frame

The top of the file was given:

```cpp
#include <fcntl.h>   // open()
#include <unistd.h>  // read(), write(), close()
#include <cerrno>    // errno
#include <cstring>   // std::strerror()
#include <iostream>
#include <string>
#include <vector>

constexpr int kStandardInput = 0;
constexpr int kStandardOutput = 1;
```

The two constants do nothing clever. They are there for the reader: `write_all(kStandardOutput, …)` says more than `write_all(1, …)`.

## TODO 1: complain

```cpp
// Prints "picat: NAME: reason" on standard error. `error` is a saved copy of errno.
void complain(const std::string& name, int error) {
  std::cerr << "picat: " << name << ": " << std::strerror(error) << "\n";
}
```

The reason arrives as a parameter. It would be shorter to read `errno` inside the function, and that works most of the time.

**A wrong version people write:** no parameter, and `std::strerror(errno)` in the last line of the function. By then several other calls have run. If one of them failed on the way, you print its reason instead of yours. Passing `errno` as an argument copies it at the moment of the call, before anything else happens.

The tests compare the complete line. A missing colon or a message on standard output fails several of them at once, which looks worse than it is.

## TODO 2: write_all

```cpp
// Writes all `size` bytes, however many calls that takes. False: a write failed, see errno.
bool write_all(int fd, const char* data, std::size_t size) {
  while (size > 0) {
    const ssize_t put = write(fd, data, size);
    if (put < 0) return false;
    data += put;  // carry on after the bytes the kernel accepted
    size -= static_cast<std::size_t>(put);
  }
  return true;
}
```

This is the most important function of the module. Follow it with 2500 bytes and a kernel that takes 1000 at a time:

| Call | `data` starts at | `size` | returns |
|---|---|---|---|
| 1 | 0 | 2500 | 1000 |
| 2 | 1000 | 1500 | 1000 |
| 3 | 2000 | 500 | 500 |
| end | 2500 | 0 | |

`size` counts what is left, and `data` points at the first byte that has not been written. The loop ends when nothing is left. If `size` is 0 from the start, `write` is never called, which is right.

The loop rests on one assumption: offered at least one byte, `write` takes at least one or returns -1. That is how files, pipes and terminals behave. If something ever answered 0 again and again, this loop would never end.

On failure the function returns `false` and prints nothing. It does not know what the user calls this output, so the caller has to do the talking. `errno` is still fresh when we return, because nothing else was called in between.

**Wrong version 1:** write once and check only for failure.

```cpp
  return write(fd, data, size) >= 0;
```

This passes 13 of the 14 tests. The one that shortens the writes catches it:

```text
  FAIL  a short write is not a failure: the rest is written by ...
        standard output is wrong from byte 1000 on: got 5000 bytes,
        expected 20000.
```

15,000 bytes are gone, and the exit code was 0. That is the worst kind of bug: data lost and success reported.

**Wrong version 2:** the loop is there, but `data += put` is missing. Now the message is different:

```text
        standard output is wrong from byte 1000 on: got 20000 bytes,
        expected 20000.
```

The number of bytes is right and the content is wrong, because each piece starts again at the beginning. If you only compare sizes, you never see it.

## TODO 3: copy_to_stdout

```cpp
// The two kinds of failure need different reactions, so one bool is not enough.
enum class CopyResult { Ok, InputFailed, OutputFailed };
```

```cpp
// Copies everything from fd to standard output. `name` is only used in error messages.
CopyResult copy_to_stdout(int fd, const std::string& name) {
  char buffer[4096];
  while (true) {
    const ssize_t got = read(fd, buffer, sizeof buffer);
    if (got < 0) {
      complain(name, errno);
      return CopyResult::InputFailed;
    }
    if (got == 0) return CopyResult::Ok;  // the only sign that the input has ended
    if (!write_all(kStandardOutput, buffer, static_cast<std::size_t>(got))) {
      complain("stdout", errno);
      return CopyResult::OutputFailed;
    }
  }
}
```

The three answers of `read` appear in order: negative, zero, positive. The check for negative has to come first, because only then is the conversion to `std::size_t` safe. A -1 turned into an unsigned size becomes a gigantic number.

**A wrong version people write:** this line after the `write_all` call, in place of the check for 0.

```cpp
    if (got < static_cast<ssize_t>(sizeof buffer)) return CopyResult::Ok;
```

"The buffer was not filled, so that must have been the last piece." With files on the SD card it even works. With a pipe it does not:

```text
  FAIL  a short read is not the end: input that arrives in pieces ...
        got was first piece, , expected first piece, second piece
```

The test sends `first piece, `, waits until it comes out, and only then sends the rest. A keyboard behaves like this, and so does every network connection you will ever open.

**Another one:** `write_all(kStandardOutput, buffer, sizeof buffer)`. It always writes 4096 bytes, and the tests report `got 4096 bytes, expected 18`. What follows the 18 real bytes is whatever was in that memory before.

**One that only `SAN=1` finds:** the habit of ending every text with a zero byte.

```cpp
    buffer[got] = '\0';
```

With small files this is harmless, and with large ones it seems to be: `./check.sh 01` says `14/14 passed`. But when `read` fills the buffer, `got` is 4096, and the last valid position is 4095. `SAN=1 ./check.sh 01` stops at that moment:

```text
…/picat.cpp:44:15: runtime error: index 4096 out of bounds for type
  'char [4096]'
```

That is UBSan's voice. Our buffer is a plain array inside a function, where Valgrind sees nothing wrong. The cure is to leave the line out. `write_all` gets the size, so nobody needs a zero byte.

**And a fourth:** no check for 0 at all. The program reads "nothing" forever. The tests stop it after three seconds and tell you which return value to look at.

## TODO 4: the loop in run

This is the second half of `run`; the first half is TODO 6:

```cpp
  if (names.empty()) names.push_back("-");

  int exit_code = 0;
  for (const std::string& name : names) {
    const CopyResult result = copy_one(name);
    if (result == CopyResult::OutputFailed) return 1;  // nowhere left to write to
    if (result == CopyResult::InputFailed) exit_code = 1;  // remember, but try the rest
  }
  return exit_code;
}
```

The `names.empty()` line was given. It removes a special case: "no arguments" becomes "one argument, `-`", and the rest of the program never needs to know.

Here you see why `CopyResult` has three values. A missing input is a problem with one file, and the others can still be copied. A broken output is a problem with everything.

**A wrong version people write:** treat both failures the same way. If both set `exit_code = 1` and go on, a full disk produces the same complaint once for every file:

```text
  FAIL  when the output is full, says so once, stops at once, ...
        standard error is wrong. It said:
        picat: stdout: No space left on device
        picat: stdout: No space left on device
```

If both return at once, one mistyped name costs the user all the files behind it, and two other tests fail.

## TODO 5: copy_one

```cpp
// Opens one input, copies it, and closes it again.
CopyResult copy_one(const std::string& name) {
  if (name == "-") return copy_to_stdout(kStandardInput, "stdin");  // not ours to close

  const int fd = open(name.c_str(), O_RDONLY);
  if (fd < 0) {
    complain(name, errno);
    return CopyResult::InputFailed;
  }
  const CopyResult result = copy_to_stdout(fd, name);
  close(fd);
  return result;
}
```

The first line was given, and its comment matters. Standard input was not opened by us, so we do not close it. What counts is who opened the descriptor, not its number. If you do close it, the second `-` in `picat - file -` gets `picat: stdin: Bad file descriptor`.

For the file that we did open, there is one `close`, and every path after a successful `open` reaches it. That is why the result goes into a variable first.

**A wrong version people write:** `return copy_to_stdout(fd, name);` with the `close(fd);` on the line below. That line never runs. Small tests pass, because the kernel cleans up when the process ends. The test with 100 files and room for 20 does not:

```text
        picat: /tmp/picat-test-l1Rq8W/16: Too many open files
```

Your device will be one process that runs for months. Nobody cleans up after it.

## TODO 6: the usage check

The first half of `run`:

```cpp
int run(std::vector<std::string> names) {
  for (const std::string& name : names) {
    if (name.size() > 1 && name[0] == '-') {
      std::cerr << "usage: picat [FILE...]\n";
      return 2;
    }
  }
```

The loop looks at all names before anything is copied. The size is checked first, so that a lone `-` stays a valid name.

**A wrong version people write:** the same `if`, but inside the copying loop. `picat a -n` then prints `a` and complains afterwards. The caller gets half a result together with "you called me wrongly". The test puts the bad option last for this reason. It tries `-n`, `--` and `-verbose`, because a check for one certain option is another common mistake.

## What is left of main

The starter's `main` caught the exceptions of unfinished TODOs. There are none left, so the solution needs only this:

```cpp
int main(int argc, char** argv) {
  return run(std::vector<std::string>(argv + 1, argv + argc));  // arguments without our own name
}
```

`argv + 1` skips the program's name, and `argv + argc` is one past the last argument. A vector made from two such positions copies everything between them.

## Look at your own program

Whatever your version looks like, watch it once from the outside. The build line makes sure that you watch your latest version:

```text
pi@sentinel:~/course/code $ cmake --build build/m01 -j2
$ strace -e trace=openat,read,write,close \
    ./build/m01/lab_picat /etc/hostname
```

At the end you should see one `openat`, a `read` with the content, a `write` with the same number of bytes, a `read` that returns 0, and a `close`. If each of those is there, you understand everything the program does.

## Where this goes next

There were two places where being careful was hard work, and both come back in module 02:

- **`close` depends on discipline.** A new `return` in the wrong place, and the file stays open. Module 02 gives you a type that closes the descriptor by itself.
- **Every call needs its own `if`, and `errno` has to be carried by hand.** Module 02 turns a failure into an exception that carries the reason with it.

The two loops stay with you for the whole course. In module 07, `write_all` returns as `send_all`, and "0 means the end" becomes "the other side has hung up". When that module says that TCP delivers a stream of bytes in pieces of any size, you will already have written the code for it.
