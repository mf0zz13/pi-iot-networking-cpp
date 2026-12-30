# Lab walkthrough: UniqueFd, line by line

Have your own version open next to this text. If your tests pass and your code looks different, compare the reasons, not the letters. Passing tests are strong evidence and no proof, so check your version against the twelve requirements too. The complete solution is in `m02-systems-cpp/lab/solution/include/nk/`.

## TODO 1: throw_errno

```cpp
// Call this immediately after a system call fails. It reads errno, and almost any other
// library call in between (even printing) is allowed to overwrite errno.
[[noreturn]] inline void throw_errno(const std::string& what) {
  throw std::system_error(errno, std::generic_category(), what);
}
```

The three arguments are what a catcher wants to know later: which error, how to read the number, and what you were doing. `inline` is there because the function stands in a header that many source files will include (lesson 8).

`[[noreturn]]` is a promise to the compiler. Thanks to it, a function such as this one gets no warning about a missing `return` at its end:

```cpp
int open_or_throw(const std::string& path) {
  const std::string what = "open " + path;  // before the call: it may change errno
  const int fd = open(path.c_str(), O_RDONLY);
  if (fd >= 0) return fd;
  nk::throw_errno(what);
}
```

Look at the line with `what`. In lesson 3 you saved `errno` first and built the text afterwards. `throw_errno` reads `errno` itself, so here it is the other way round: the text has to be ready **before** the system call. If you write `nk::throw_errno("open " + path)`, C++ builds the text first and then calls the function, which reads whatever `errno` is by then. With such a short text it will nearly always work. That is no reason to rely on it.

**A wrong version people write:** `std::system_category()` in place of `std::generic_category()`. On Linux you hardly notice, because both give the same text. The course settles on one of them, so that every error looks the same to the code that catches it. The test checks the name:

```text
std::string(e.code().category().name()) was system, expected generic
```

**Another one:** printing the error first and throwing afterwards. If the printing changes `errno`, you get the message `open /etc/sentinel.conf: Success`. When you see "Success" in an error message, look for a call that came in between.

## TODO 2: operator bool

```cpp
// 0 is a valid descriptor (standard input), so "do I own something?" means >= 0, not != 0.
explicit operator bool() const noexcept { return fd_ >= 0; }
```

**Wrong versions:** `return fd_;` or `return fd_ != 0;`. In both, -1 counts as "yes" and 0 as "no", which is exactly the wrong way round.

`fd_ > 0` is more treacherous. It works in every normal run, until somebody starts the program with standard input closed. Then the first `open` returns 0, and the owner of that file believes that it is empty. The test asks for descriptor 0 for this reason: "the empty value is -1, not 0".

You met the same question with `std::optional`: "is there something?" is not "is it different from zero?".

## TODO 3: release

```cpp
// Give up ownership without closing. The caller must now close the descriptor.
int release() noexcept { return std::exchange(fd_, -1); }
```

`std::exchange` stores -1 and returns the old value. Written out, it is three lines:

```cpp
const int old = fd_;
fd_ = -1;
return old;
```

**A wrong version:** `return fd_;`. The number goes out, but the object keeps it. Now there are two owners. In the finished class this one mistake fails four tests, because both moves are built on `release`. When several tests fail together, begin with the lowest TODO number.

Read the name literally: release **lets go**. It doesn't close. If you call `fd.release();` and ignore the result, you have written a leak. You need it rarely, for example when a C function takes the descriptor over from you.

## TODO 4: reset

```cpp
// Close what we own, then own `fd` instead.
void reset(int fd = -1) noexcept {
  const int old = std::exchange(fd_, fd);
  // close() is never retried: on Linux the descriptor is gone even when close() reports EINTR,
  // so a retry could close a descriptor that another thread has just opened.
  if (old >= 0 && old != fd) ::close(old);
}
```

All rules about closing live here, and nowhere else in the class. ("Another thread" is another part of the program that runs at the same time; module 12 is about that.) Go through the cases:

| Call | `old` | `fd` | What happens |
|---|---|---|---|
| owns 5, `reset()` | 5 | -1 | closes 5, now empty |
| owns 5, `reset(7)` | 5 | 7 | closes 5, now owns 7 |
| empty, `reset(7)` | -1 | 7 | closes nothing, now owns 7 |
| owns 5, `reset(5)` | 5 | 5 | closes nothing, still owns 5 |
| empty, `reset()` | -1 | -1 | nothing |

`reset` takes over the number that you give it, and so does the constructor. After `fd.reset(n)` you must not close `n` yourself. Lesson 6's rule that a plain `int fd` is borrowed is for functions that are not owners.

**Wrong version 1:** leaving out `old != fd`. Then `reset(5)` on an owner of 5 closes 5 and keeps the number: a stale number, held by the owner itself.

**Wrong version 2:** leaving out `old >= 0`. The third row of the table then calls `close(-1)`. The kernel answers "Bad file descriptor", and nothing worse happens. But failing calls of your own making hide the real ones when you search a trace with `strace`. The test: "reset() called close(-1)".

**Wrong version 3:** being thorough.

```cpp
while (::close(old) != 0 && errno == EINTR) {}   // do not do this
```

`EINTR` means "interrupted". For some calls, trying again is the right reaction. For `close` on Linux it is not. The descriptor is gone after the first call, whatever `close` reports. A second call either fails, or closes a file that somebody has just opened. The test makes `close` claim that it was interrupted, and counts the calls.

Is it right to throw the answer of `close` away? For a sensor, or a file that you only read, yes. For a file that you have written, the answer can matter. You know the way out from the tutorial: close and check before the object ends, as `finish` did. With `UniqueFd` that is `::close(fd.release())`, and then a look at the result.

## TODO 5: the destructor

```cpp
~UniqueFd() { reset(); }
```

`reset()` already means "close if you own something".

**A wrong version:** `~UniqueFd() { ::close(fd_); }`. In the simple case it is fine. But every moved-from object ends with -1 inside, and then the program calls `close(-1)`. The test: "the destructor called close(-1)".

**Another one:** `if (fd_ > 0) reset();`. The question is asked twice, and the second time wrongly: a descriptor 0 stays open. The test lets an owner of 0 reach the end of its block and counts.

## TODO 6: move construction

```cpp
UniqueFd(UniqueFd&& other) noexcept : fd_(other.release()) {}
```

One expression does both halves of a handover: it takes the number and empties the source.

**The wrong version nearly everybody writes once:**

```cpp
UniqueFd(UniqueFd&& other) noexcept : fd_(std::move(other.fd_)) {}
```

It has `std::move` in it, so it looks like a move. But moving an `int` copies it. The test says so:

```text
  FAIL  TODO 6: move construction hands over ownership and closes nothing
        after the move the source still holds 3, expected -1. Moving an int
        only copies it
  FAIL  all together: 100 descriptors in a growing vector, each closed ...
        descriptor 3 was closed while the vector grew, but it should still
        be open
```

The second failure shows what it leads to. The vector grows and moves its elements to a larger block. The hollowed-out originals end, and close descriptors that the new elements still own. (A view into the vector from before would be worthless now too, as lesson 6 showed.)

The compiler's own version, written as `= default`, does the same thing. That is why a class with a raw `int` resource needs these functions written by hand.

## TODO 7: move assignment

```cpp
UniqueFd& operator=(UniqueFd&& other) noexcept {
  if (this != &other) reset(other.release());
  return *this;
}
```

Read it from the inside out. `other.release()` empties the source and returns its number. `reset(…)` closes what this object owned and stores the new number.

**Wrong version 1:** `fd_ = other.release();`. The target's old descriptor is overwritten and never closed. No error, no crash, one leak per assignment. The test: "was not closed by the assignment (a leak)".

**Wrong version 2:** `reset(); fd_ = other.release();` without the `if`. Follow a self-move through it. `reset()` closes the descriptor and stores -1. Then `release()` returns -1. The object has destroyed what it owned.

**Wrong version 3:** `std::swap(fd_, other.fd_);`, which exchanges the two numbers. Nothing leaks, and you will see this in other people's code. But the target's old file now lives on in the source, until that ends. Requirement 10 wants it closed at once, and the source empty.

**Wrong version 4:** `if (this != &other && other) reset(other.release());`. It looks careful: nothing to take, so do nothing. But then `fd = std::move(empty);` leaves the old file open in `fd`. An empty source is a handover too, and the target ends up empty.

Something to notice: our line would survive a self-move even without the `if`. `release()` empties the object first, so `reset` finds nothing to close and puts the number back. All tests pass. We keep the check all the same, because it says openly what the reader would otherwise have to work out.

## What you did not have to write

```cpp
explicit UniqueFd(int fd = -1) noexcept : fd_(fd) {}

UniqueFd(const UniqueFd&) = delete;
UniqueFd& operator=(const UniqueFd&) = delete;

int get() const noexcept { return fd_; }
```

The deleted copies prevent a second owner. `explicit` prevents an accidental one: a function that takes a `UniqueFd` can't be called with a plain `3`. The default value -1 makes `nk::UniqueFd fd;` an empty object, which later classes use for a member that is filled in afterwards.

## The whole class

Without the comments:

```cpp
class UniqueFd {
 public:
  explicit UniqueFd(int fd = -1) noexcept : fd_(fd) {}
  ~UniqueFd() { reset(); }

  UniqueFd(const UniqueFd&) = delete;
  UniqueFd& operator=(const UniqueFd&) = delete;

  UniqueFd(UniqueFd&& other) noexcept : fd_(other.release()) {}
  UniqueFd& operator=(UniqueFd&& other) noexcept {
    if (this != &other) reset(other.release());
    return *this;
  }

  int get() const noexcept { return fd_; }

  explicit operator bool() const noexcept { return fd_ >= 0; }

  int release() noexcept { return std::exchange(fd_, -1); }

  void reset(int fd = -1) noexcept {
    const int old = std::exchange(fd_, fd);
    if (old >= 0 && old != fd) ::close(old);
  }

 private:
  int fd_;
};
```

Count the calls to `::close`: one. Every descriptor that this class closes goes through that line. If there is ever a mistake in how we close, there is one place to repair.

## Where these headers go next

- **Module 03** reaches the Pi's pins through a file in `/dev`. The chip and each pin that you ask for are descriptors, so `UniqueFd` closes them. The LED class starts with an empty `UniqueFd` member and move-assigns the real one into it: TODO 7 at work.
- **Module 07** has `tcp_connect` return a `UniqueFd`. A conversation across the network ends when its owner does.
- **Module 08** returns a descriptor together with the visitor's address, in a small struct. The struct can be moved without a line of extra code, because its members can.
- **`throw_errno`** follows almost every system call from now on.

One habit goes with them. When you see `int fd` in the parameter list of an ordinary function, read "borrowed". When you see `UniqueFd`, read "owner". Only the owner's own constructor and `reset` take a plain number over. The compiler checks the second for you. The first stays a promise between you and the next reader.
