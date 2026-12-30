# Lab: UniqueFd, the first two headers of netkit

## Goal

Write the type that will own every descriptor for the rest of the course: files, pins, sensors, network conversations. With it comes a helper that turns a failed system call into an exception. These are the first two headers of **netkit**, your own library.

## What you already have

- From lessons 2 and 3: destructors, `std::system_error`, and why a guard closes on every way out.
- From lessons 4 and 5: deleted copies, `std::exchange`, the empty state, move construction and move assignment.
- From lesson 8: the layout of a header, and which copy of it your tests use.
- The starter, in `m02-systems-cpp/lab/starter`:

| File | What to do |
|---|---|
| `include/nk/error.hpp` | TODO 1 |
| `include/nk/unique_fd.hpp` | TODO 2 to 7 |
| `fdsoak.cpp` | nothing; a program that uses your headers |

The class outline, the constructor, `get()` and the deleted copies are done. Each function you write is one to three lines long. All commands start in `~/course/code`:

```text
pi@sentinel:~ $ cd ~/course/code
pi@sentinel:~/course/code $ nano m02-systems-cpp/lab/starter/include/nk/error.hpp
```

Three things in the code are new:

- `explicit operator bool() const` is the function that runs when an object stands in an `if`. The `const` at its end is the one from `get()` in lesson 2. `explicit` stops it from turning the object into a number elsewhere. Without it, `int n = fd;` would compile and store 1, not the descriptor.
- `[[noreturn]]` tells the compiler that a function never comes back, because it always throws.
- `::close` with two colons in front means "the `close` outside every namespace and class": the system call.

## Requirements

**`nk::throw_errno(what)`**

1. It throws a `std::system_error` with the current value of `errno`, `std::generic_category()` and the text `what`. Its `what()` then reads like `open /etc/x: No such file or directory`.

**`nk::UniqueFd`**: an object either owns one descriptor or is **empty**. Empty means that the stored number is -1.

2. `if (fd)` is true when the object owns a descriptor. Descriptor 0 is a real descriptor and counts as owned.
3. `release()` returns the descriptor, does **not** close it, and leaves the object empty.
4. `reset(new_fd)` closes the descriptor owned so far and then owns `new_fd`. `reset()` without an argument closes and leaves the object empty. Descriptor 0 is closed like any other.
5. An empty object never calls `close`, not even `close(-1)`. That holds for `reset` and for the destructor.
6. `reset(fd.get())` changes nothing. The descriptor stays open.
7. `close` is called once per descriptor and never repeated, even if it returns -1.
8. The destructor closes what the object owns, also descriptor 0, and also when an exception ends the block.
9. Move construction hands the descriptor to the new object. Nothing is closed, and the source is empty.
10. Move assignment closes what the target owned, takes over the source's descriptor, and leaves the source empty. If the source was empty, both are empty afterwards.
11. Moving an object into itself changes nothing.
12. Copying stays impossible, and both `explicit` words stay.

The same rules as a table. Say `fd` owns 5, unless it is empty:

| Call | `close` is called for | Afterwards |
|---|---|---|
| `int n = fd.release();` | nothing | `fd` is empty, and **you** must close `n` |
| `fd.reset(7);` | 5 | `fd` owns 7 |
| `fd.reset(fd.get());` | nothing | `fd` still owns 5 |
| `fd.reset(7);` on an empty `fd` | nothing | `fd` owns 7 |
| `fd = std::move(other);`, `other` owns 7 | 5 | `fd` owns 7, `other` is empty |
| `fd = std::move(other);`, `other` is empty | 5 | both are empty |

The constructor and `reset` take over the number that they are given. You must not close it yourself any more.

Why requirement 7? On Linux a descriptor is gone after `close`, even when `close` reports an error. Its number may already belong to another file, and trying again could close **that** one. It is lesson 1's stale number once more.

> **Common mistake:** Throwing in one of the functions marked `noexcept`. That ends the program on the spot. For this reason the unfinished TODOs in `unique_fd.hpp` don't throw. They give a harmless wrong answer, and the tests tell you which one is missing.

## Suggested path

Work in the order of the numbers. Later functions can use earlier ones, and that saves you most of the work.

| After | Function | `test_error` | `test_unique_fd` |
|---|---|---|---|
| the start | – | 0/4 | 4/15 |
| TODO 1 | `throw_errno` | 4/4 | 4/15 |
| TODO 2 | `operator bool` | 4/4 | 5/15 |
| TODO 3 | `release` | 4/4 | 7/15 |
| TODO 4 | `reset` | 4/4 | 10/15 |
| TODO 5 | destructor | 4/4 | 12/15 |
| TODO 6 | move construction | 4/4 | 14/15 |
| TODO 7 | move assignment | 4/4 | 15/15 |

Four checks of `test_unique_fd` pass from the beginning, because an object that does nothing does nothing wrong either. Run `./check.sh 02` after each TODO, and delete the `(void)…;` lines when you fill one in.

If you want to begin again, `git checkout m02-systems-cpp/lab/starter` brings the starter back. **It throws your version away without asking.**

## Hints

<details><summary>TODO 1: what goes in?</summary>
The three parts from the table in lesson 3, in the same order. Delete the old <code>throw</code>.
</details>

<details><summary>TODO 2: which comparison?</summary>
Which numbers can be a descriptor? 0, 1, 2, 3 and so on. Which number means empty?
</details>

<details><summary>TODO 3: I need the old value and must overwrite it</summary>
That is what <code>std::exchange</code> does in one step. See the end of <code>demos/moved_from.cpp</code>.
</details>

<details><summary>TODO 4: in which order?</summary>
Lesson 5, "The other order, for numbers": store the new number, keep the old one in a variable, then decide whether the old one has to be closed.
</details>

<details><summary>TODO 4: when is the old one closed?</summary>
Two conditions, both needed: the old number is a real descriptor, and it is not the same as the new number. One <code>if</code>, one <code>::close</code>, no loop.
</details>

<details><summary>TODO 5: isn't this something I have already?</summary>
Yes. The end of an object means: close if you own something. One of your functions does that when it is called without an argument.
</details>

<details><summary>TODO 6: the source still holds the number</summary>
Copying <code>other.fd_</code> is not enough, and neither is <code>std::move</code>: an int has nothing to hand over. Your <code>release()</code> returns the number <em>and</em> empties the object. Call it on <code>other</code>.
</details>

<details><summary>TODO 7: where do I start?</summary>
With the table in lesson 5: is it me, finish with the old, take the new, empty the source. With <code>reset</code> and <code>release</code>, the last three are a single call. Then <code>return *this</code>.
</details>

## Test it

```text
pi@sentinel:~/course/code $ ./check.sh 02
pi@sentinel:~/course/code $ SAN=1 ./check.sh 02
```

`test_unique_fd` brings its own `close`, which writes down each call. So a failure can tell you exactly what happened. The descriptor's number may differ:

```text
  FAIL  TODO 5: the descriptor is closed at the end of the scope
        descriptor 7 was not closed at the end of the scope (a leak)
```

("Scope" is another word for the block in which a variable lives.) The lab is finished when both commands end with these two lines, one for each test program:

```text
4/4 passed
15/15 passed
```

`SAN=1` uses the memory checkers from module 01 and takes about a minute. If it stops before any test has run, the table in module 01, lesson 6, has the cure.

## On the bench

`fdsoak` opens the Pi's temperature sensor 5000 times, once for every reading, and it uses your headers. `check.sh` builds in a folder of its own, so bring `build/m02` up to date first:

```text
pi@sentinel:~/course/code $ cmake --build build/m02 -j2
pi@sentinel:~/course/code $ ./build/m02/lab_fdsoak
reading 1 on descriptor 3: 36511
reading 5000 on descriptor 3: 36024
```

The same descriptor number, first and last, and the whole run takes a fraction of a second. If the folder `build/m02` is missing, make it again with `cmake -S m02-systems-cpp -B build/m02`.

Now break it. Put `//` in front of the line in your destructor, build again, and ask for 100 readings:

```text
pi@sentinel:~/course/code $ ./build/m02/lab_fdsoak 100
reading 1 on descriptor 3: 32615
reading 100 on descriptor 102: 32615
```

Two good readings and no error, and yet 100 files are open. **A descriptor number that climbs is the sign of a leak**, long before anything fails. How long it takes to fail depends on a limit. `ulimit -Sn` shows yours, often 1024. Set it to 1024 for one run. The parentheses start a second shell, and the limit ends with it:

```text
pi@sentinel:~/course/code $ (ulimit -Sn 1024; ./build/m02/lab_fdsoak)
reading 1 on descriptor 3: 32615
fdsoak: open /sys/class/thermal/thermal_zone0/temp: Too many open files
```

Three descriptors were taken at the start, so reading 1022 found no free number. With a limit of 8192, the same broken program ends without any error. Repair the destructor, and build once more.

On a PC without the sensor, give the program any small text file: `./build/m02/lab_fdsoak 5000 /etc/hostname`.

## Stretch goals

- Rewrite `templog` from the tutorial with `nk::UniqueFd` in place of `OpenFile`. In `~/bench`, compile it with `-I ~/course/code/m02-systems-cpp/lab/starter/include`. Can `Recorder` do without the `unique_ptr` now? And what replaces `finish()`?
- Write a class `Timed` that remembers `steady_clock::now()` in its constructor and prints the elapsed milliseconds in its destructor. RAII is useful for more than closing.
