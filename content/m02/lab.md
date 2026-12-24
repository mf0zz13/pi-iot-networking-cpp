# Lab: UniqueFd, the first two headers of netkit

## Goal

Write the type that will own every descriptor for the rest of the course: files, pins, sensors, network conversations. With it comes a helper that turns a failed system call into an exception. These are the first two headers of **netkit**, your own library.

## What you already have

- From lesson 2: destructors, `std::system_error`, and why a plain guard closes on every way out.
- From lesson 3: deleted copies, move construction, move assignment, `std::exchange`, and what a moved-from object must look like.
- From lesson 5: the layout of a header-only library.
- The starter, in `m02-systems-cpp/lab/starter`:

| File | What to do |
|---|---|
| `include/nk/error.hpp` | TODO 1 |
| `include/nk/unique_fd.hpp` | TODO 2 to 7 |
| `fdsoak.cpp` | nothing; a program that uses your headers |

The class outline, the constructor, `get()` and the deleted copies are done. Each function you write is one to three lines long.

## Requirements

**`nk::throw_errno(what)`**

1. Throws a `std::system_error` that carries the current value of `errno`, `std::generic_category()` and the text `what`. Its `what()` then reads like `open /etc/x: No such file or directory`.

**`nk::UniqueFd`**: an object either owns one descriptor or is **empty**. Empty means that the stored number is -1.

2. `if (fd)` is true when the object owns a descriptor. Descriptor 0 is a real descriptor and counts as owned.
3. `release()` returns the descriptor, does not close it, and leaves the object empty.
4. `reset(new_fd)` closes the descriptor owned so far and then owns `new_fd`. `reset()` without an argument closes and leaves the object empty.
5. An empty object never calls `close`, not even `close(-1)`.
6. `reset(fd.get())` changes nothing. The descriptor stays open.
7. `close` is called exactly once per descriptor, and never repeated, even if it returns -1.
8. The destructor closes what the object owns, also when an exception ends the block.
9. Move construction hands the descriptor to the new object. Nothing is closed, and the source is empty.
10. Move assignment closes what the target owned, takes over the source's descriptor, and leaves the source empty.
11. Moving an object into itself changes nothing.
12. Copying stays impossible, and both `explicit` words stay.

> **Common mistake:** Throwing in one of the `noexcept` functions. That would end the program on the spot. For this reason, the unfinished TODOs in `unique_fd.hpp` do not throw. They give a harmless wrong answer, and the tests tell you which one is still missing.

Why requirement 7? On Linux, a descriptor is gone after `close`, even when `close` reports an error. Its number may already belong to another file, and trying again could close *that* one: lesson 1's stale number once more.

## Suggested path

The numbers are the order to work in. Later functions can use earlier ones, and that saves you most of the work.

| Step | Function | `test_unique_fd` afterwards |
|---|---|---|
| TODO 1 | `throw_errno` | 4/15 (and `test_error` 4/4) |
| TODO 2 | `operator bool` | 5/15 |
| TODO 3 | `release` | 7/15 |
| TODO 4 | `reset` | 10/15 |
| TODO 5 | destructor | 12/15 |
| TODO 6 | move construction | 14/15 |
| TODO 7 | move assignment | 15/15 |

Four tests pass from the beginning, because an object that does nothing also does nothing wrong.

Two words in the code are new:

- `explicit operator bool() const` is the function that runs when an object stands in an `if`. `explicit` stops it from turning the object into a number anywhere else. That matters here: without it, `int n = fd;` would compile and store 1, not the descriptor.
- `[[noreturn]]` tells the compiler that a function never comes back, because it always throws. The compiler can then leave out warnings about a missing `return` after it.

`::close` with two colons means "the `close` outside every namespace and class", the system call from module 01.

## Hints

<details><summary>TODO 1: what goes in?</summary>
The three parts from the table in lesson 2, in the same order. Delete the old <code>throw</code>.
</details>

<details><summary>TODO 2: which comparison?</summary>
Which numbers can be a descriptor? 0, 1, 2, 3 and so on. Which number means empty?
</details>

<details><summary>TODO 3: I need the old value and must overwrite it</summary>
That is what <code>std::exchange</code> does in one step. See the end of <code>demos/moved_from.cpp</code>.
</details>

<details><summary>TODO 4: in which order?</summary>
Lesson 3 names two orders for replacing what an object owns. Take the second: remember the old number, store the new one, then decide whether the old one has to be closed.
</details>

<details><summary>TODO 4: when is the old one closed?</summary>
Two conditions, both needed: the old number is a real descriptor, and it is not the same as the new number. One <code>if</code>, one <code>::close</code>, no loop.
</details>

<details><summary>TODO 5: isn't this the same as something I have?</summary>
Yes. Ending an object's life means: close if you own something. One of your functions does that when it is called without an argument.
</details>

<details><summary>TODO 6: the source still holds the number</summary>
Copying <code>other.fd_</code> is not enough, and neither is <code>std::move</code>: an int has nothing to hand over. Your <code>release()</code> from TODO 3 returns the number <em>and</em> empties the object. Call it on <code>other</code>.
</details>

<details><summary>TODO 7: where do I start?</summary>
Compare with <code>ScratchFile</code> in lesson 3: check for a self-move, release the old thing, take the new one, <code>return *this</code>. With <code>reset</code> and <code>release</code>, the middle part is a single call.
</details>

## Test it

```text
pi@sentinel:~/course/code $ ./check.sh 02
pi@sentinel:~/course/code $ SAN=1 ./check.sh 02
```

The second program, `test_unique_fd`, brings its own `close`, which also writes down each call. So a failure can tell you exactly what happened. The descriptor's number may differ:

```text
  FAIL  TODO 5: the descriptor is closed at the end of the scope
        descriptor 11 was not closed at the end of the scope (a leak)
```

This module has two test programs, so there are two counts, 4 + 15 checks. The lab is finished when both commands end like this:

```text
100% tests passed, 0 tests failed out of 2

Total Test time (real) =   0.01 sec
4/4 passed
15/15 passed
```

## On the bench

`fdsoak` opens the Pi's temperature sensor 5000 times, once for every reading. It uses your headers:

```text
pi@sentinel:~/course/code $ cmake -S m02-systems-cpp -B build/m02
pi@sentinel:~/course/code $ cmake --build build/m02 -j2
pi@sentinel:~/course/code $ ./build/m02/lab_fdsoak
```

Expected on the Pi, with your own temperatures:

```text
reading 1 on descriptor 3: 48212
reading 5000 on descriptor 3: 48699
```

The same descriptor number, first and last. Now empty the body of your destructor, build again and repeat. Around reading 1,000 the kernel has had enough:

```text
reading 1 on descriptor 3: 48212
fdsoak: open /sys/class/thermal/thermal_zone0/temp: Too many open files
```

Put the destructor back. On a PC without the sensor, give the program any small text file: `./build/m02/lab_fdsoak 5000 /etc/hostname`.

## Stretch goals

- Rewrite `templog` from the tutorial with `nk::UniqueFd` in place of `OpenFile`. Compile it with `-I ~/course/code/m02-systems-cpp/lab/starter/include`. Can `Recorder` do without the `unique_ptr` now?
- Write a class `Timed` that remembers `steady_clock::now()` in its constructor and prints the elapsed milliseconds in its destructor. RAII is useful for more than closing.
