# When the kernel says no, or only partly yes: errno and short counts

**Where we are.** In lesson 4 you opened and read a file with four system calls. `first_read` had two weaknesses. When something failed it could not say why, and it called `read` and `write` once and hoped for the best. A device that runs for months cannot do either.

## Two kinds of bad news

Imagine you ask a warehouse for 600 boxes. One possible answer is "no", and then you want to know the reason. The other is "here are 400". That is not a refusal. You take the 400 and ask again for the rest. System calls answer in both ways, and many beginner bugs come from mixing the two up.

## "No": -1 and errno

When a call fails, it returns -1 and the reason is stored as a number in **errno**.

> **Key term — errno:** a variable that holds the reason for the most recent failure. It is only meaningful straight after a call has reported failure. A call that succeeds does not reset it to zero.

Each number has a name in `<cerrno>` and a text, which `std::strerror(number)` from `<cstring>` gives you:

| Name | Number | Text | Typical cause |
|---|---|---|---|
| `ENOENT` | 2 | No such file or directory | wrong path |
| `EBADF` | 9 | Bad file descriptor | using a closed descriptor |
| `EACCES` | 13 | Permission denied | the file belongs to someone else |
| `EISDIR` | 21 | Is a directory | reading a folder as a file |
| `EMFILE` | 24 | Too many open files | forgotten `close` calls |
| `ENOSPC` | 28 | No space left on device | the SD card is full |

Two rules cover it:

1. Look at `errno` only after the return value said that the call failed.
2. Copy it into your own variable before calling anything else. Printing or closing can replace the value. Passing `errno` to a function as an `int` argument also makes a copy.

You will also meet `EINTR`, "Interrupted system call", in the manual. It means that a notice from Linux broke off a call that was waiting. The programs of this module don't ask for such notices, and they use none of the few special calls that can be broken off without asking. So you don't need to handle it yet. Module 07 does.

> **Common mistake:** Writing `close(fd); std::cerr << std::strerror(errno);` after a failed `read`. If `close` fails too, you report the wrong reason.

## "Partly yes": short counts

`read` answers in one of three ways, and each needs its own reaction:

| `read` returned | Meaning | What to do |
|---|---|---|
| more than 0 | that many bytes, maybe fewer than you asked for | use them, then read again |
| 0 | the input has ended | stop |
| -1 | failure | look at `errno` |

Getting fewer bytes than you asked for is called a **short read**. It does not mean the file has ended. It means "this is what I have right now". Only 0 means the end. (That holds when you ask for at least one byte. Ask for none, and you always get 0.)

`write` can come up short as well. If you offer 600 bytes and it returns 400, the first 400 are written. The other 200 are your job:

```text
data                data + 400        data + 600
 |                      |                  |
 v                      v                  v
 +----------------------+------------------+
 |  written: 400        |  still to do: 200|
 +----------------------+------------------+
                        ^
              the next write starts here
```

The next call starts at `data + 400` and offers 200. That one may be short too. Say the kernel takes only 100 of them. Then the call after that starts at `data + 500` and offers the last 100. So in real code this is a loop: move forward by what `write` returned, until nothing is left. Your own bytes stay where they are the whole time, because `write` copies them.

```visual
file: write-the-rest.html
caption: 600 bytes, and a kernel that takes them in three portions. Watch data and size.
text: On the left are the 600 bytes of your program, as six cards of 100. A pointer called data stands before the first byte that is still to do, and size says how many are left. On the right are the copies that the kernel has taken. There are six steps.
  Step 1: you offer 600 bytes. The kernel takes 400, and write returns 400. That is no failure.
  Step 2: you move data forward by 400, to start + 400. size is now 200.
  Step 3: you offer the 200. This time the kernel takes 100, and write returns 100. It has 500 in all.
  Step 4: you move data forward by 100, to start + 500, and size is 100. What counts is what write returned, not what you offered.
  Step 5: you offer the last 100, and the kernel takes them all.
  Step 6: you move data to start + 600. size is 0, so you stop. Every byte went over once, and in order.
  The picture is a simulation: how much the kernel takes each time is made up.
```

With ordinary files, short counts are rare. That is what makes them dangerous. The careless version works on your desk for weeks. With network connections, from module 07 on, short reads happen all the time.

## See it in C++

`demos/count_reads.cpp` reads to the end and reports every answer:

```cpp
// Reads a file, or standard input, to the end and reports what every read returned.
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>    // errno
#include <cstring>   // std::strerror()
#include <iostream>
#include <string>

int main(int argc, char** argv) {
  int fd = 0;  // no argument: read standard input
  if (argc == 2) {
    fd = open(argv[1], O_RDONLY);
    if (fd < 0) {
      const int error = errno;  // save it first: later calls may overwrite it
      std::cerr << "open " << argv[1] << ": error " << error << ", " << std::strerror(error) << "\n";
      return 1;
    }
  }

  char buffer[4096];
  long total = 0;
  while (true) {
    const ssize_t got = read(fd, buffer, sizeof buffer);
    if (got < 0) {
      const int error = errno;
      std::cerr << "read: error " << error << ", " << std::strerror(error) << "\n";
      return 1;
    }
    std::cout << "asked for " << sizeof buffer << ", got " << got << std::endl;  // endl: show it now
    if (got == 0) break;  // 0: the input has ended
    total += got;
  }
  std::cout << "total " << total << " bytes\n";
  return 0;
}
```

- Each failure copies `errno` into `error` first, and only then prints.
- The loop has two ways out: failure, and `got == 0`. A `got` smaller than the buffer is not a way out.
- `std::endl` sends the line out immediately. With `"\n"` the text could sit in `std::cout`'s own buffer, and you would not see the answers arrive one by one.

## Run it

You built the module in lesson 3, so the program is ready. First, three failures:

```text
pi@sentinel:~/course/code $ ./build/m01/count_reads /nope
open /nope: error 2, No such file or directory
pi@sentinel:~/course/code $ ./build/m01/count_reads /tmp
read: error 21, Is a directory
pi@sentinel:~/course/code $ ./build/m01/count_reads /etc/shadow
open /etc/shadow: error 13, Permission denied
```

`/etc/shadow` holds the password data and belongs to root, so your user may not open it.

The folder `/tmp` is the interesting one. Here are its two calls in `strace`:

```text
openat(AT_FDCWD, "/tmp", O_RDONLY)      = 3
read(3, 0x7fc2d02f68, 4096)             = -1 EISDIR (Is a directory)
```

The first call went well, and the trouble came with the second. (Nothing was stored, so `strace` can show only the address of the buffer.) **Remember:** one good answer says nothing about the next call. Check each of them.

Now two pieces of text through a pipe, one second apart:

```text
$ (printf 'abc'; sleep 1; printf 'defgh') | ./build/m01/count_reads
asked for 4096, got 3
asked for 4096, got 5
asked for 4096, got 0
total 8 bytes
```

The first `read` returned 3 of 4096 bytes, and the input had not ended. A program that stopped there would have lost `defgh`.

Start `./build/m01/count_reads` with no argument and it reads your keyboard. Type a line and press Enter: one short read per line. Press **Ctrl-D** on an empty line to say "no more input", and `read` returns 0. A keyboard is special here: Ctrl-D ends the input once, not for good. A program that calls `read` again after the 0 waits for new typing. A file or a pipe that has ended keeps answering 0.

You can see both with `cat - -`, which reads its standard input to the end twice:

```text
$ echo hi | cat - -
hi
$ cat - -
one
one
two
two
```

The pipe had nothing left for the second round. In the second run we typed `one`, Enter, Ctrl-D, and `cat` was still there, waiting for `two`. Only another Ctrl-D ended it.

A short write is harder to catch, so `demos/short_write.cpp` arranges one. It first asks the kernel, with a call named `setrlimit`, to allow this program files of at most 1000 bytes, as if the disk were nearly full. That set-up is at the top of the file and is not today's subject. A small helper makes one `write` and prints the answer:

```cpp
ssize_t write_and_report(int fd, const char* data, std::size_t size) {
  const ssize_t put = write(fd, data, size);
  const int error = errno;
  std::cout << "asked to write " << size << ", write returned " << put;
  if (put < 0) std::cout << " (" << std::strerror(error) << ")";
  std::cout << "\n";
  return put;
}
```

`main` first makes a file of its own. `mkstemp` creates one in `/tmp` under a name that did not exist before, so no file of yours can be hit, and at the end the program deletes it. Then it offers 600 bytes twice:

```cpp
  const std::string text(600, 'x');
  write_and_report(fd, text.data(), text.size());                  // fits
  const ssize_t put = write_and_report(fd, text.data(), text.size());  // only partly fits
  if (put > 0) {
    // Carry on from the first byte that was NOT written.
    const std::size_t done = static_cast<std::size_t>(put);
    write_and_report(fd, text.data() + done, text.size() - done);
  }
```

```text
pi@sentinel:~/course/code $ ./build/m01/short_write
asked to write 600, write returned 600
asked to write 600, write returned 400
asked to write 200, write returned -1 (File too large)
```

The second call was not a failure, so it gave no reason. You had to ask for the remaining 200 bytes to learn that there was no room. A program that never compares the count loses 200 bytes and reports success.

Now look at the first line of the output again. With ordinary files that is the answer you get nearly always, however large the file is. **Remember:** a program with a single `write` passes nearly every trial by hand, and loses data on the one day that matters. You have to write the loop before you have ever seen it needed.

> **Pi 4B limit:** A small SD card fills up, often because of a device's own log. The write that hits the limit can look exactly like this. Linux has a pretend full disk to practise on, called `/dev/full`. Try `echo hello > /dev/full`: the shell answers `write error: No space left on device`. Its counterpart `/dev/null` accepts everything and keeps nothing.

> **On the bench:** Run `count_reads` on `/sys/class/thermal/thermal_zone0/temp`. The sensor file gives its few bytes in one read, then 0. Even a sensor has an end.

## The manual is on the Pi

How would you know all this without a course? From the manual pages, which you installed in lesson 2:

```text
pi@sentinel:~ $ man 2 read
```

The number is the section: 1 for commands, 2 for system calls, 3 for C library functions such as `strerror`. `q` leaves, and `/` followed by a word searches. Three headings answer most questions: SYNOPSIS lists the headers and the parameters, RETURN VALUE says how success and failure look, and ERRORS lists each `errno` name with its cause. Get used to opening the page whenever you meet a new call.

## Check yourself

1. `read` returns 10 when you asked for 4096. Has the input ended?

<details><summary>Answer</summary>You cannot tell. Read again. Only a return value of 0 says that it has ended.</details>

2. `write(fd, data, 500)` returns 120. What is the next call?

<details><summary>Answer</summary><code>write(fd, data + 120, 380)</code>. Starting at <code>data</code> again would send the first 120 bytes twice.</details>

3. A program prints `strerror(errno)` after every call, and shows an old error although the call worked. Why?

<details><summary>Answer</summary>Successful calls do not reset <code>errno</code>. It may only be read after a call has returned failure.</details>

## Recap

- -1 means failure. Copy `errno` at once, then turn it into text with `std::strerror`.
- Fewer bytes than you asked for is normal. For `read`, only 0 means the end.
- After a short `write`, carry on at the first byte that was not written.

These bugs at least leave a trace in a return value. The next lesson is about bugs that leave none, and the tools that find them.
