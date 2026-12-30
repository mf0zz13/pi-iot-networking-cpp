# How a program talks to the kernel: processes, descriptors and system calls

**Where we are.** In lesson 3 you sent text through standard output and standard error, and the shell redirected them for you. That works because of a mechanism we have not looked at yet. Everything your device will do, from reading a sensor to sending a message, goes through the same mechanism.

## The kernel's service counter

Think of a bank. You cannot walk into the vault. You go to a counter, fill in a request, and a clerk does the work. When you open an account, you get a number. From then on you say "number 3, please", and the clerk looks up the rest.

Your program is the customer and the kernel is the clerk. A program can calculate all it likes in its own memory. It cannot touch the disk, the network or the pins. For those it must hand in a request and wait for the answer. That request is a **system call**.

```text
+----------------------------------+
| your program (a process)         |
|   its own memory, its own code   |
+----------------+-----------------+
                 |  system call:
                 |  read(3, buffer, 64)
                 v
+----------------------------------+
| the kernel                       |
|   checks the request, does it,   |
|   returns a number               |
+----------------+-----------------+
                 v
     SD card, network, sensors
```

> **Key term — process:** one running program, with its own private memory and a number, the **process id**. Start `greet` twice and you have two processes from one file.

## File descriptors

When a process opens a file, the kernel remembers which file, whether it may be read or written, and how far you have got. It gives the process a small number that stands for all of this.

> **Key term — file descriptor:** a small whole number, starting at 0, that names one open file or channel of this process. The number means nothing in any other process.

When you start a program from the shell in the usual way, three are already open before `main` begins:

| Descriptor | Channel | C++ stream |
|---|---|---|
| 0 | standard input | `std::cin` |
| 1 | standard output | `std::cout` |
| 2 | standard error | `std::cerr` |

The kernel always gives out the lowest free number, so after a usual start the first file you open gets 3. A program should never count on a certain number, though: whoever starts it can open more channels, or leave one closed. Use what `open` returned. Follow the table of one process while it opens and closes files:

```visual
file: descriptor-table.html
caption: One call per step. Before step 4, guess which number c.txt will get.
text: On the left is what your program holds: the call it makes, what comes back, what is in its buffer, and the number it remembers for each file. On the right is what the kernel keeps: a table with the places 0 to 4. The places 0, 1 and 2 hold standard input, standard output and standard error the whole time. There are five steps.
  Step 1: open("a.txt"). 3 is the lowest free number. The kernel puts a.txt there and gives the program a 3.
  Step 2: open("b.txt"). 3 is taken, so b.txt gets 4.
  Step 3: close(3) returns 0, which means that it worked. Place 3 is free again, and b.txt stays at 4. The program still remembers 3 for a.txt, but this 3 is now old.
  Step 4: open("c.txt"). 3 is the lowest free number again, so now it stands for c.txt.
  Step 5: the program wants to read a.txt and uses its old 3. read returns 6, which looks like any good answer. But the 6 bytes in the buffer come from c.txt, and no call complains.
  The picture is a simulation.
```

The same calls as a table:

```text
 call                   answer   open after it
 (main starts)                   0 1 2
 open("a.txt", …)       3        0 1 2 3
 open("b.txt", …)       4        0 1 2 3 4
 close(3)               0        0 1 2   4
 open("c.txt", …)       3        0 1 2 3 4
```

After the last line, 3 stands for another file than before. A program that still uses its old 3 for `a.txt` now reads `c.txt`. `read` returns a normal count, the buffer holds bytes of the wrong file, and no call complains.

"File" is meant broadly. On Linux, a keyboard, a temperature sensor, a pin and a network connection are all reached through descriptors. Learn these four calls and you have the base for every one of them:

| Call | Request | Answer |
|---|---|---|
| `open(path, flags)` | open this file | a new descriptor, or -1 |
| `read(fd, buffer, size)` | give me up to `size` bytes | how many you got, 0 at the end, or -1 |
| `write(fd, data, size)` | take up to `size` bytes | how many were taken, or -1 |
| `close(fd)` | I am finished with this number | 0, or -1 |

The counts have the type `ssize_t`, a whole number that can be negative. Sizes you pass in have the type `std::size_t`, which cannot. That is why code around `read` checks for a negative answer first, and only then converts it with `static_cast<std::size_t>(got)`.

> **Coming from C#:** `File.OpenRead` returns an object that knows its position and is closed by `using`. Here you hold a bare `int`. Nothing closes it for you while the program runs. Module 02 fixes that.

## See it in C++

`demos/first_read.cpp` makes each call once:

```cpp
// One open, one read, one write, one close: four system calls, nothing hidden.
#include <fcntl.h>   // open()
#include <unistd.h>  // read(), write(), close(), getpid()
#include <iostream>

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: first_read FILE\n";
    return 2;
  }
  std::cerr << "my process id is " << getpid() << "\n";

  const int fd = open(argv[1], O_RDONLY);
  if (fd < 0) {
    std::cerr << "open failed\n";
    return 1;
  }
  std::cerr << "open gave me file descriptor " << fd << "\n";

  char buffer[64];
  const ssize_t got = read(fd, buffer, sizeof buffer);
  close(fd);
  if (got < 0) {
    std::cerr << "read failed\n";
    return 1;
  }
  std::cerr << "read gave me " << got << " bytes\n";

  const ssize_t put = write(1, buffer, static_cast<std::size_t>(got));
  return put == got ? 0 : 1;
}
```

- `O_RDONLY` means "open read-only". The kernel will refuse a `write` on this descriptor.
- `open` wants the path as a C string, which `argv[1]` is. If you have a `std::string`, pass `path.c_str()`.
- `char buffer[64]` is our memory. We tell `read` where it is and how big it is. `read` never puts in more than we allow, but it may well put in less.
- `got` is the only thing that says how much of the buffer is real. The bytes after that are leftovers. There is no `'\0'` at the end, so `buffer` is not a C string.
- `write(1, …)` goes to standard output. We pass `got`, not `sizeof buffer`.
- The messages use `std::cerr`, so that descriptor 1 carries nothing but the file's content.

## Run it

The Pi's processor has a temperature sensor inside. The kernel presents it as a file under `/sys`. Nothing in that folder is on the SD card. It is a view into the kernel: when you read this file, the kernel asks the sensor and hands you the answer as text.

```text
pi@sentinel:~/course/code $ cat /sys/class/thermal/thermal_zone0/temp
35537
pi@sentinel:~/course/code $ ./build/m01/first_read /sys/class/thermal/thermal_zone0/temp
my process id is 1927108
open gave me file descriptor 3
read gave me 6 bytes
36024
```

Six bytes: five digits and a newline. The unit is thousandths of a degree, so this is 36.024 °C. Yours depends on the room and on what cools the processor. On a Pi at rest, anything from about 20 to 70 °C is normal. You have just read a hardware sensor from C++.

Now run it once more, and send the output to a file:

```text
$ ./build/m01/first_read /sys/class/thermal/thermal_zone0/temp > /tmp/out.txt
my process id is 2197532
open gave me file descriptor 3
read gave me 6 bytes
$ cat /tmp/out.txt
33589
```

The three reports are meant for you, and they came to the screen through descriptor 2. Only the value went through descriptor 1. Another program can use this file as it is. **Remember:** results go to standard output, everything else to standard error.

If the shell says `./build/m01/first_read: No such file or directory`, the module is not built yet, or you are in another folder. Go back to the two `cmake` commands of lesson 3.

> **On the bench:** Run the command every few seconds and watch the value move a little by itself. No part of this needs the breadboard: the sensor is inside the processor.

## Watch the calls with strace

`strace` runs a program and writes down every system call it makes. `-o` puts the report in a file, so it does not mix with the program's output. This run uses an ordinary file with the same content, made with `printf`:

```text
$ printf '48212\n' > /tmp/fake_temp
$ strace -o /tmp/trace.txt ./build/m01/first_read /tmp/fake_temp
$ tail -13 /tmp/trace.txt
write(2, "\n", 1)                       = 1
openat(AT_FDCWD, "/tmp/fake_temp", O_RDONLY) = 3
write(2, "open gave me file descriptor ", 29) = 29
write(2, "3", 1)                        = 1
write(2, "\n", 1)                       = 1
read(3, "48212\n", 64)                  = 6
close(3)                                = 0
write(2, "read gave me ", 13)           = 13
write(2, "6", 1)                        = 1
write(2, " bytes\n", 7)                 = 7
write(1, "48212\n", 6)                  = 6
exit_group(0)                           = ?
+++ exited with 0 +++
```

(`tail -13` prints the last 13 lines of a file.) Read a line as: call, arguments, `=`, answer. Three things are worth seeing:

- `open` shows up as `openat`, a newer form that the C library uses for you. `AT_FDCWD` means "relative to the current folder".
- `std::cerr` ends in `write(2, …)`. Every stream you ever used was built on calls like this.
- `exit_group` is the last request of a program that ends normally: "end this process, with exit code 0". It never returns, so strace prints `?` for the answer.

The whole file has 84 lines. Most of the others load the program, before `main` starts. That is why we look at the end.

To record only some calls, name them: `strace -e trace=openat,read,write,close -o /tmp/trace.txt` and then the program, as before.

> **Common mistake:** Passing `sizeof buffer` to `write` after a `read`. You then send leftover memory along with the data. In a network program, that can leak a password to a stranger.

## Check yourself

1. You start a program from the shell in the usual way. It opens two files, closes the **second**, then opens a third. Which descriptor does the third file get?

<details><summary>Answer</summary>4. The first two files got 3 and 4, and closing the second frees 4 again. 3 is still taken, so 4 is the lowest free number.</details>

2. In the trace, why does `read(3, …, 64)` return 6?

<details><summary>Answer</summary>64 is the most we would accept. The file held only 6 bytes, so that is what we got.</details>

3. Two processes both hold descriptor 3. Is it the same file?

<details><summary>Answer</summary>Not in general. Each process has its own table, so the same number can stand for different files.</details>

## Recap

- A process can only reach the outside world by asking the kernel, through system calls.
- A file descriptor is a small number for one open file or channel; 0, 1 and 2 are normally open from the start.
- `strace` shows every request and every answer.

Our demo said "open failed" without saying why, and it hoped that one `read` was enough. Next you learn how the kernel gives its reasons, and why one call is often not enough.
