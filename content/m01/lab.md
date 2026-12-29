# Lab: picat, a program that loses nothing

## Goal

Write `picat`. It copies files, or its standard input, to standard output. That sounds like almost nothing, and it is what `cat` does. The work is in the promise: every byte arrives, in order, or the user is told what went wrong. Later you will move sensor readings and commands across a network with the same two loops.

## What you already have

- From lesson 4: `open`, `read`, `write`, `close`, and descriptors 0, 1 and 2.
- From lesson 5: `errno`, `std::strerror`, and what short reads and short writes mean.
- From the tutorial: the form of an error message, and saving `errno` before the next call.
- The starter, `m01-pi-bench/lab/starter/picat.cpp`. It compiles already. The includes, the function signatures and `main` are done, and six TODOs are left.

All commands of this lab start in `~/course/code`. After the tutorial or a new login you are somewhere else, so go there first. Then open the file in the editor of your choice, for example:

```text
pi@sentinel:~ $ cd ~/course/code
pi@sentinel:~/course/code $ nano m01-pi-bench/lab/starter/picat.cpp
```

If you ever want to begin again from the untouched starter, `git checkout m01-pi-bench/lab/starter/picat.cpp` brings it back. **It throws your version away without asking.**

The starter defines one small type for you: `enum class CopyResult { Ok, InputFailed, OutputFailed };`. It works like an `enum` in C#: a value is exactly one of the three names, and you write it with the type in front, as in `return CopyResult::Ok;`. You compare it with `==`.

An unfinished TODO throws an exception, and `main` turns that into a line such as `picat is not finished: TODO 2: write_all`. When you fill a TODO in, delete its `throw`, and any `(void)…;` lines beside it.

## Requirements

**Copying**

1. `picat A B C` writes the contents of A, then B, then C to standard output, and nothing else.
2. Any bytes are copied unchanged, including zero bytes. An empty file gives no output, and that is not an error.
3. With no arguments, `picat` copies standard input until it ends.
4. The name `-` means standard input. It may appear anywhere, and more than once. Each `-` reads until `read` returns 0. If the input is a file or a pipe, a second `-` finds it already at its end and copies nothing, and that is not an error. (At a keyboard each `-` waits for typing of its own, until you press Ctrl-D on an empty line. `cat` does the same.) Your program did not open standard input, so it must not close it. Close only what you opened.
5. A short read is not the end. Whatever arrived is written at once, without waiting for a full buffer.
6. A short write is not a failure. The remaining bytes are written by further calls.

**Errors.** Every message goes to standard error, on a line of its own, exactly in this form: `picat: NAME: REASON`. REASON is the text from `std::strerror`.

7. If a file cannot be opened or read, NAME is the name as the user typed it. For standard input, NAME is `stdin`. `picat` then carries on with the next name.
8. If standard output cannot be written, NAME is `stdout`. `picat` prints this message once and stops at once, without touching any further names. This is about a `write` that returns -1. In `picat big.txt | head -1` the reader leaves early, and then Linux ends `picat` inside `write`, without a message, as it does with `cat`. That case is not part of this lab. Module 07 explains it.
9. If any argument starts with `-` and is longer than one character, print `usage: picat [FILE...]` on standard error and copy nothing, not even files named before it. This includes `--`.

**Exit code**

| Code | When |
|---|---|
| 0 | everything was copied |
| 1 | at least one input failed, or the output failed |
| 2 | wrong use (requirement 9) |

**Housekeeping**

10. Every file you open is closed before the next one is opened. A test copies 100 files with room for only 20 open descriptors.
11. Move the data with `read` and `write`, not with `std::ifstream` or `std::cout`. The tests cannot see this directly, but `strace` can, and it is the point of the lab. Error messages may use `std::cerr`.

## Suggested path

The TODO numbers are the order that lets you test earliest. It is not the order in the file.

1. **TODO 1, `complain`:** one line of output. You know it from the tutorial.
2. **TODO 2, `write_all`:** write until nothing is left. Draw the picture from lesson 5 first, with `data` and `size` on it.
3. **TODO 3, `copy_to_stdout`:** the read loop. Three possible answers from `read`, three reactions.
4. **TODO 4, the loop in `run`:** call `copy_one` for every name and work out the exit code. Now `picat` works with standard input. Try it before you go on. Expect 3/14 tests.
5. **TODO 5, `copy_one`:** open, copy, close. Expect 13/14.
6. **TODO 6, the usage check:** in `run`, before anything is copied. 14/14.

Until TODO 4 is done, every test fails and says so. That is expected. Run `./check.sh 01` after TODO 4, 5 and 6, and compare the `N/14 passed` line with the numbers above.

To try it by hand:

```text
pi@sentinel:~/course/code $ cmake -S m01-pi-bench -B build/m01
pi@sentinel:~/course/code $ cmake --build build/m01 -j2
pi@sentinel:~/course/code $ echo hello | ./build/m01/lab_picat
hello
```

**Repeat the `cmake --build` line after every change.** `./check.sh` builds in a folder of its own and leaves `build/m01` as it was. If `./build/m01/lab_picat` says that a TODO is not finished although the tests pass, you are running yesterday's program.

## Hints

<details><summary>TODO 2: how should the loop be built?</summary>
Let the parameters themselves shrink. After each successful call, <code>data</code> moves forward and <code>size</code> gets smaller. The loop runs while there is something left.
</details>

<details><summary>TODO 2: by how much?</summary>
By what <code>write</code> returned, not by what you asked for. The return value is an <code>ssize_t</code>. Check it for failure first, then convert it with <code>static_cast&lt;std::size_t&gt;(…)</code>.
</details>

<details><summary>TODO 3: when do I stop?</summary>
There are exactly three ways out: <code>read</code> failed, <code>read</code> returned 0, or <code>write_all</code> failed. "Got less than the buffer holds" is not on the list.
</details>

<details><summary>TODO 3: my output is right, but followed by rubbish</summary>
Look at the size you hand to <code>write_all</code>. How many bytes of the buffer are real this time?
</details>

<details><summary>TODO 4: one file failed. What now?</summary>
Keep an <code>int exit_code = 0;</code> outside the loop. <code>InputFailed</code> sets it to 1 and the loop goes on. <code>OutputFailed</code> returns 1 right there: there is nowhere left to write to.
</details>

<details><summary>TODO 5: "Too many open files"</summary>
One path through your function does not reach <code>close</code>. Store the result of the copy in a variable, close, then return the variable.
</details>

<details><summary>TODO 6: where does it go?</summary>
In a loop of its own that finishes before the copying starts. If you check inside the copying loop, files named before the bad option have already been copied. A name is an option if <code>name.size() &gt; 1 &amp;&amp; name[0] == '-'</code>.
</details>

## Test it

```text
pi@sentinel:~/course/code $ ./check.sh 01
pi@sentinel:~/course/code $ SAN=1 ./check.sh 01
```

Each must end with `14/14 passed`. The second runs the same tests with the checkers from lesson 6 and takes a minute or two. Do both: a write outside your buffer passes the first without a word. If the second complains, look for the first line that names `picat.cpp`. If it stops with `Configuring incomplete`, a checker is missing and your code was not tested: the table in lesson 6 has the cure.

One test plays a trick you cannot easily do by hand. It stops `picat` at each write to standard output and lowers the number of bytes to 1000 at most, so you get real short writes. If only that test fails, look at `write_all`.

## On the bench

Nothing is wired yet. First bring `build/m01` up to date with your finished code. Your sensor is the one in the processor:

```text
$ cmake --build build/m01 -j2
$ ./build/m01/lab_picat /sys/class/thermal/thermal_zone0/temp
35537
$ echo $?
0
```

Your number will be another one.

Then try your program on the Pi's own files and compare it with the real `cat`. `cmp` compares two files and prints nothing when they are equal:

```text
$ cat /usr/bin/gdb > /tmp/a
$ ./build/m01/lab_picat /usr/bin/gdb > /tmp/b
$ cmp /tmp/a /tmp/b
```

Last, fill the pretend disk:

```text
$ ./build/m01/lab_picat /etc/hostname > /dev/full
picat: stdout: No space left on device
$ echo $?
1
```

## Stretch goals

- Run `strace -c ./build/m01/lab_picat /usr/bin/gdb > /dev/null`. It counts the calls. Change the buffer to 16 bytes, then to 65536, and compare. What does each system call cost you?
- Add an option `-n` that numbers the lines. The provided test expects `-n` to be refused, so do this in a copy.
- Read `man 2 close`. When can `close` fail, and what could `picat` do about it?
