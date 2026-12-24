# Finding bugs that hide: gdb and AddressSanitizer

**Where we are.** Since lesson 3 you can watch a program's conversation with the kernel, using `strace`, and since lesson 4 you check every answer. But some bugs never reach the kernel. They happen inside the program's own memory, and the program may look perfectly healthy while they do.

## Writing past the end

Picture a row of eight lockers that belong to you, in a hallway full of lockers. You put something in the ninth. Nothing stops you, and no alarm rings. Whoever owns the ninth locker finds the damage later, and has no idea that it was you.

C++ memory works like that. If you have eight bytes and write a ninth, the language makes no promise about what happens next. The program may crash at once, crash an hour later in a different function, or seem to work.

> **Coming from C#:** An array there checks every index and throws `IndexOutOfRangeException`. `buffer[8]` in C++ is normally not checked. That is why you need the tools in this lesson.

## Three tools, three questions

| Tool | The question it answers | Cost |
|---|---|---|
| `strace` | What did the program ask the kernel, and what was the answer? | much slower while it runs |
| `gdb` | What is in the variables at this line, and how did we get here? | your time: you drive it |
| AddressSanitizer | Did the program touch memory it does not own? | roughly twice as slow, more memory |

`gdb`, the debugger, stops a program where you choose and lets you look around.

**AddressSanitizer**, ASan for short, is a compiler feature. It adds a check to memory accesses, and leaves guarded gaps around each block of memory. The first access that lands in a gap stops the program with a report. You switch it on with a flag when you compile:

```text
 without ASan             with ASan
+--------+---------      +-----+--------+-----+
| 8 bytes| other         |guard| 8 bytes|guard|
|        | data          |     |        |     |
+--------+---------      +-----+--------+-----+
          ^ 9th write                    ^ 9th write:
            does silent                    stop and
            damage                         report
```

## See it in C++

This program reads one word and prints it. It has a real bug, one that experienced programmers still write. Try to find it before you read on.

```cpp
// Reads one word from standard input and prints it back. It has a real memory bug.
#include <unistd.h>
#include <iostream>
#include <vector>

void show_word(int fd) {
  std::vector<char> buffer(8);
  const ssize_t got = read(fd, buffer.data(), buffer.size());
  if (got < 0) return;
  const std::size_t length = static_cast<std::size_t>(got);
  buffer[length] = '\0';  // mark the end of the text
  std::cout << "you typed: " << buffer.data() << "\n";
}

int main() {
  show_word(0);
  return 0;
}
```

- `read` returns the number of bytes it stored, from 0 to 8.
- The bytes have no `'\0'` at the end, as you saw in lesson 3. Printing them as a C string needs one, so the program adds it at `buffer[length]`.
- If `read` filled all eight places, `length` is 8. The valid positions are 0 to 7. The program writes to the ninth locker.

The idea was reasonable. It only goes wrong when the input is long enough.

## Run it

Normal build first:

```text
pi@sentinel:~/course/code $ echo raspberry | ./build/m01/off_by_one
you typed: raspberr
```

No crash and no complaint. The word was cut to eight letters, which looks like a design choice. This is why testing by looking at the output is not enough.

Now the same source with the checker. The new part is `-fsanitize=address,undefined`. The second word adds a smaller checker, UBSan, for other undefined behaviour, such as a number that grows too large for its type.

```text
$ g++ -std=c++20 -Wall -Wextra -Wpedantic -g -fsanitize=address,undefined \
    m01-pi-bench/demos/off_by_one.cpp -o /tmp/off_by_one
$ echo hi | /tmp/off_by_one
you typed: hi

$ echo raspberry | /tmp/off_by_one
==9769==ERROR: AddressSanitizer: heap-buffer-overflow on address …
WRITE of size 1 at 0x502000000018 thread T0
    #0 0x558f86b0b5ef in show_word(int) m01-pi-bench/demos/off_by_one.cpp:11
    #1 0x558f86b0b71a in main m01-pi-bench/demos/off_by_one.cpp:16
…
0x502000000018 is located 0 bytes after 8-byte region …
allocated by thread T0 here:
…
    #8 0x558f86b0b519 in show_word(int) m01-pi-bench/demos/off_by_one.cpp:7
```

The real report is longer; `…` marks what is cut here. Your addresses will differ. A report this size looks alarming, so read it in this order:

1. **The first line** names the kind of mistake. A heap buffer overflow is an access outside a block of memory that was requested while running. A `std::vector` keeps its elements in such a block.
2. **The next line** says whether it was a read or a write, and how many bytes.
3. **The first line below it that names your file** is where it happened: line 11.
4. **"0 bytes after 8-byte region"** says how far outside you were: the very next byte.
5. **"allocated by"** shows where that block came from: line 7, the vector.

With the short word `hi`, ASan stayed quiet. It only checks code that runs, with the input you give it. That is why the course's tests use long, odd and empty inputs.

## Look around with gdb

ASan says where. `gdb` shows what the variables were. We use the normal build and stop just before the bad line. gdb also prints a few lines about breakpoints and libraries, which are left out here:

```text
pi@sentinel:~/course/code $ echo raspberry > /tmp/word.txt
pi@sentinel:~/course/code $ gdb -q ./build/m01/off_by_one
(gdb) break off_by_one.cpp:11
(gdb) run < /tmp/word.txt
Breakpoint 1, show_word (fd=0) at …/demos/off_by_one.cpp:11
11	  buffer[length] = '\0';  // mark the end of the text
(gdb) print got
$1 = 8
(gdb) print length
$2 = 8
(gdb) print buffer.size()
$3 = 8
(gdb) backtrace
#0  show_word (fd=0) at …/demos/off_by_one.cpp:11
#1  0x00005555555553e2 in main () at …/demos/off_by_one.cpp:16
(gdb) continue
Continuing.
you typed: raspberr
[Inferior 1 (process 10202) exited normally]
(gdb) quit
```

`length` is 8 and so is the size. There is the bug, in numbers. gdb calls the program it controls the "inferior".

| Command | Short | What it does |
|---|---|---|
| `break file.cpp:11` | `b` | stop before this line runs |
| `run` | `r` | start; arguments and `<` as in the shell |
| `next` | `n` | run one line, without going into functions |
| `step` | `s` | run one line, going into functions |
| `print x` | `p` | show a variable |
| `backtrace` | `bt` | show who called whom to get here |
| `continue` | `c` | run on to the next stop |
| `quit` | `q` | leave |

gdb knows line numbers and names because of `-g`, which the course's CMake files always use. If it asks about "debuginfod", answer `n`: that is a service for downloading details about the system's own libraries, and you only need your own code. When a program crashes with "Segmentation fault", run it again inside gdb: it stops at the crash, and `backtrace` shows the line.

**The fix** is to have one place more than we ever read: ask `read` for `buffer.size() - 1` bytes. There is always room for the `'\0'` then. Better still, don't add a `'\0'` at all, and carry the length along. The rest of the course does that.

> **Common mistake:** Finding a crash, adding `std::cout` lines, and seeing the crash disappear. Your extra lines moved things around in memory. The bug is still there. Run ASan first.

> **Pi 4B limit:** ASan needs clearly more memory and time, and a Pi has less of both than your laptop. Use it while you develop, on every lab. Do not ship it on the device.

For labs you never type the flag. `SAN=1 ./check.sh 01` builds everything with both checkers and runs the same tests.

> **On the bench:** Still only the Pi. Run all of this over SSH, so you know the tools work here before the first wire goes in.

## Check yourself

1. The normal build printed `raspberr` without complaint. Is that evidence that it is correct?

<details><summary>Answer</summary>No. It wrote one byte outside its memory, and this time nothing visible depended on that byte.</details>

2. ASan reports nothing for input `hi`. What does that tell you?

<details><summary>Answer</summary>Only that this run, with this input, was clean. ASan checks what is executed.</details>

3. Your program prints the right text but leaves files open. Which tool shows it quickest?

<details><summary>Answer</summary><code>strace -e trace=openat,close</code>. Look for opens of your own files that have no matching close.</details>

## Recap

- C++ does not check indexes for you. A write outside your memory can stay invisible.
- ASan stops at the first bad access and names the line; `SAN=1` turns it on for a lab.
- gdb stops where you say and shows variables and callers.

You now have the calls, the error rules and the tools. In the tutorial you put them together in a small instrument: a thermometer for the Pi's own processor.
