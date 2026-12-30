# Finding bugs that hide: Valgrind, UBSan and gdb

**Where we are.** Since lesson 4 you can watch a program's conversation with the kernel, using `strace`, and since lesson 5 you check every answer. But some bugs never reach the kernel. They happen inside the program's own memory, and the program may look perfectly healthy while they do.

## Writing past the end

Picture a row of eight lockers that belong to you, in a hallway full of lockers. You put something in the ninth. Nothing stops you, and no alarm rings. Whoever owns the ninth locker finds the damage later, and has no idea that it was you.

C++ memory works like that. If you have eight bytes and write a ninth, the language makes no promise about what happens next. The program may crash at once, crash an hour later in a different function, or seem to work.

> **Key term — undefined behaviour:** an operation for which C++ promises nothing at all. Writing past the end is one case. A sum that does not fit into an `int` is another.

> **Coming from C#:** An array there checks every index and throws `IndexOutOfRangeException`. `buffer[8]` in C++ is normally not checked. That is why you need the tools in this lesson.

## Four tools, four questions

| Tool | The question it answers | How you use it |
|---|---|---|
| `strace` | What did the program ask the kernel? | put it in front of the program |
| **Valgrind** | Did the program use memory it does not own, or never give some back? | put it in front of the program |
| **UBSan** | Did a calculation or an array index go wrong? | a compiler flag |
| `gdb` | What is in the variables at this line? | you drive it, line by line |

**Valgrind** runs your finished program on a processor that it imitates in software. It keeps a note for every block of memory that the program asks for while running, and looks at each access. That is thorough and slow. The 14 tests of the lab need less than a second, and about half a minute under Valgrind.

**UBSan** is short for "undefined behaviour sanitizer". The compiler builds small checks into your program, for example around every addition of two `int`s. That costs little time.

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
- The bytes have no `'\0'` at the end, as you saw in lesson 4. Printing them as a C string needs one, so the program adds it at `buffer[length]`.
- If `read` filled all eight places, `length` is 8. The valid positions are 0 to 7. The program writes to the ninth locker.

The idea was reasonable. It only goes wrong when the input is long enough.

## Run it

You built it in lesson 3. The input comes from `echo`, which adds a newline to its text. So `echo raspberry` sends ten bytes: nine letters and the newline. First without any help:

```text
pi@sentinel:~/course/code $ echo raspberry | ./build/m01/off_by_one
you typed: raspberr
```

No crash and no complaint. The word was cut to eight letters, because `read` asked for no more than eight bytes. The `y` and the newline stayed behind. That looks like a design choice. So looking at the output is not enough.

Now with Valgrind in front. `-q` leaves out its greeting:

```text
$ echo raspberry | valgrind -q ./build/m01/off_by_one
==1927459== Invalid write of size 1
==1927459==    at 0x108CF0: show_word(int) (off_by_one.cpp:11)
==1927459==    by 0x108D77: main (off_by_one.cpp:16)
==1927459==  Address 0x4de3088 is 0 bytes after a block of
             size 8 alloc'd
==1927459==    at 0x4885C0C: operator new(unsigned long) …
…
==1927459==    by 0x108C9B: show_word(int) (off_by_one.cpp:7)
==1927459==    by 0x108D77: main (off_by_one.cpp:16)
…
you typed: raspberr
```

The real report is longer; `…` marks what is cut here. The number between the `==` is the process id. A report of this size looks alarming, so read it in this order:

1. **The first line** names the kind of mistake: a write of one byte where the program may not write.
2. **The first line below it that names your file** is where it happened: line 11. The lines after it say who called.
3. **"0 bytes after a block of size 8"** says how far outside you were: the very next byte.
4. **"alloc'd"** starts a second list. It shows where that block came from. Again, look for your own file: line 7, the vector. Everything between is the inside of the standard library.

A second report follows, `Invalid read`: `std::cout` reads the same ninth byte. Always repair the first mistake first. The others are often its consequences.

Valgrind did not prevent anything. The wrong byte was written in both runs, and your program printed the same line. The only difference is that this time you were told.

```visual
file: ninth-byte.html
caption: The same bug, without and with Valgrind. Switch between the two at step 2 and at step 3.
text: On the left is what really happens in memory: the buffer with the places 0 to 7, and under it place 8, which is not yours. On the right is the terminal, which is all that you see. You choose whether the program runs without or with Valgrind. There are three steps, and the left side is the same in both runs.
  The input is raspberry and a newline, written \n: ten bytes.
  Step 1: read puts r a s p b e r r into the places 0 to 7 and returns 8, so length is 8. The y and the newline stay behind in the input.
  Step 2: buffer[8] = '\0' goes into place 8. That is the wrong write. Without Valgrind you see nothing. With Valgrind the terminal shows "Invalid write of size 1" and the line, off_by_one.cpp:11.
  Step 3: printing reads up to the '\0' in place 8. Without Valgrind the terminal shows "you typed: raspberr", and nothing tells you about the damage. With Valgrind a second report comes first, "Invalid read of size 1", and then the same output.
  The picture is a simulation of the two runs above, and Valgrind's reports are shortened.
```

Try it with a short word: `echo hi | valgrind -q ./build/m01/off_by_one`. That is three bytes with the newline, so there is room, and Valgrind stays quiet. It only judges what the program really does, with the input you give it. That is why the course's tests use long, odd and empty inputs.

**The fix** is to have one place more than we ever read: ask `read` for `buffer.size() - 1` bytes. Then there is always room for the `'\0'`. Better still, don't add a `'\0'` at all, and carry the length along. The rest of the course does that.

## What Valgrind does not see

`demos/day_average.cpp` averages one temperature reading per second over a whole day. The heart of it:

```cpp
  const int millidegrees = 48212;       // the same reading all day, to keep it easy to check
  const int seconds = 24 * 60 * 60;
  int sum = 0;
  for (int i = 0; i < seconds; ++i) sum += millidegrees;
  std::cout << "average: " << sum / seconds / 1000.0 << " C\n";
```

```text
pi@sentinel:~/course/code $ ./build/m01/day_average
average: -1.498 C
```

The average of nothing but 48.212 is below zero. Valgrind has no objection, because every byte belongs to the program. Now compile with UBSan:

```text
$ g++ -std=c++20 -Wall -Wextra -Wpedantic -g -fsanitize=undefined \
    m01-pi-bench/demos/day_average.cpp -o /tmp/day_average
$ /tmp/day_average
m01-pi-bench/demos/day_average.cpp:8:41: runtime error: signed
  integer overflow: 2147458904 + 48212 cannot be represented
  in type 'int'
average: -1.498 C
```

(A `\` at the end of a line means "the command goes on". The message is wrapped here.) An `int` ends at 2,147,483,647, and after half a day the sum was too large for it. With `long`, which has 64 bits on the Pi, it fits.

Neither tool replaces the other:

| Mistake | Valgrind | UBSan |
|---|---|---|
| writing behind a `std::vector` or other memory from `new` | reports it | silent |
| memory from `new` that is never given back | reports it with `--leak-check=full` | silent |
| `buffer[8]` in a plain array `char buffer[8]` inside a function | silent | reports it |
| an `int` sum that does not fit into an `int` | silent | reports it |

The last row is about types with a sign, such as `int` and `long`. For unsigned types such as `std::size_t`, C++ defines what happens: the sum starts again at 0. That is no undefined behaviour, so UBSan says nothing, although the result can be just as wrong for you.

So the course uses both together. For labs you never type any of this:

```sh
SAN=1 ./check.sh 01
```

`SAN=1` in front of a command sets a switch for this one run. The script now builds your lab with UBSan and runs all its tests under Valgrind, which takes a minute or two. Its first line tells you which checkers it has chosen. On your Pi:

```text
-- Memory checkers: UBSan + Valgrind Memcheck (ASan cannot start on this kernel)
```

That line is good news: the checkers work. Your lab is still untouched, so its tests fail after it, with `0/14 passed`, as in lesson 3. Other beginnings mean something else:

| You see | What it means, and what to do |
|---|---|
| the line above, then failing tests | The checkers work, and the lab is not finished. |
| `SAN=1: ASan cannot start on this kernel; install valgrind …`, then `Configuring incomplete` | Your lab was not even built. Valgrind is missing; the words about ASan only say why it is needed. |
| `Valgrind smoke test failed` | Valgrind is there but does not work, most often because its partner `libc6-dbg` is missing or has another version. |
| `-- Memory checkers: ASan + UBSan` | You are on another computer, where the third tool below does start. Its reports are worded differently. |

The cure for the second and the third row is the same. Then repeat the `SAN=1` line:

```sh
sudo apt install -y valgrind libc6-dbg
```

`valgrind --version` must then answer with a number. If the computer is not yours and `sudo` refuses, ask whoever looks after it to install these two packages. Until then, `./check.sh 01` without `SAN=1` still works.

## The tool that does not start here

That line mentions a third name. **AddressSanitizer**, or ASan, is what most people on a PC use in place of Valgrind. It is a compiler flag, `-fsanitize=address`, and it is faster. You will read about it on many websites. On your Pi it ends before your `main` begins, whatever the program is:

```text
AddressSanitizer: CHECK failed: sanitizer_allocator_primary64.h:131
… (0x500000000000, 0xfffffffffffffff4) …
```

Your program is not to blame, and nothing is missing. ASan wants to put its notes at one fixed address, `0x500000000000`, which is 80 TiB from the start. The kernel that you installed in lesson 1 gives each program addresses of 39 bits, and they end at 512 GiB. The place does not exist. This is a choice made when that kernel was built, not a limit of the board: another system on the same Pi can behave differently.

If a text tells you to use `-fsanitize=address`, do this on the Pi: compile with `-fsanitize=undefined` instead, and start the program like this, with your own program at the end:

```sh
valgrind -q --leak-check=full ./build/m01/first_read /etc/hostname
```

`--leak-check=full` belongs to it: without it, `valgrind -q` says nothing about memory that is never given back. For a bug like today's you get the same finding in other words. ASan's `heap-buffer-overflow` is Valgrind's `Invalid write` or `Invalid read`, "after a block". The tools don't cover exactly the same mistakes, though, so silence from these two is not the same as silence from ASan. And silence from any of them is no proof that a program is right.

## Look around with gdb

Valgrind says where. `gdb`, the debugger, shows what the variables were. It stops the program at a line you choose. Its extra lines about breakpoints and libraries are left out here:

```text
pi@sentinel:~/course/code $ echo raspberry > /tmp/word.txt
pi@sentinel:~/course/code $ gdb -q ./build/m01/off_by_one
(gdb) break off_by_one.cpp:11
(gdb) run < /tmp/word.txt
Breakpoint 1, show_word (fd=0)
    at …/demos/off_by_one.cpp:11
11        buffer[length] = '\0';  // mark the end of the text
(gdb) print length
$1 = 8
(gdb) print buffer.size()
$2 = 8
(gdb) backtrace
#0  show_word (fd=0) at …/demos/off_by_one.cpp:11
#1  0x0000005555550d78 in main () at …/demos/off_by_one.cpp:16
(gdb) continue
Continuing.
you typed: raspberr
[Inferior 1 (process 1927362) exited normally]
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

gdb and Valgrind know line numbers because of `-g`, which the course's build always sets. When a program crashes with "Segmentation fault", start it in gdb with `run`: it stops at the crash, and `backtrace` shows the line.

> **Common mistake:** Finding a crash, adding `std::cout` lines, and seeing the crash disappear. Your extra lines moved things around in memory. The bug is still there. Run Valgrind first.

> **On the bench:** Still only the Pi. Run all of this over SSH, so that you know the tools work here before the first wire goes in.

## Check yourself

1. The normal build printed `raspberr` without complaint. Is that evidence that it is correct?

<details><summary>Answer</summary>No. It wrote one byte outside its memory, and this time nothing visible depended on that byte.</details>

2. `picat`, the program of the lab, will use `char buffer[4096];` inside a function. You write `buffer[got]` with `got` equal to 4096. Which tool tells you?

<details><summary>Answer</summary>UBSan. It is a plain array inside a function, and there Valgrind sees nothing wrong. <code>SAN=1</code> runs both, so you don't have to remember.</details>

3. Your program prints the right text but leaves files open. Which tool shows it quickest?

<details><summary>Answer</summary><code>strace -e trace=openat,close</code>. Look for opens of your own files that have no matching close.</details>

## Recap

- C++ does not check indexes or sums for you. The damage can stay invisible.
- Valgrind watches memory, UBSan watches calculations and array indexes. `SAN=1 ./check.sh 01` runs both.
- gdb stops where you say and shows variables and callers.

You now have the calls, the error rules and the tools. In the tutorial you put them together in a small instrument: a thermometer for the Pi's own processor.
