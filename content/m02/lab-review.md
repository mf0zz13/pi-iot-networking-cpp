# Lab walkthrough: UniqueFd, line by line

Have your own version open next to this text. If your tests pass and your code looks different, compare the reasons and not the letters.

## TODO 1: throw_errno

```cpp
[[noreturn]] inline void throw_errno(const std::string& what) {
  throw std::system_error(errno, std::generic_category(), what);
}
```

The three arguments are the three things a caller wants to know later: which error, how to read the number, and what you were doing.

`inline` is there because the function lives in a header that many source files will include. `[[noreturn]]` tells the compiler that nothing comes after a call to it. That is why this compiles without a warning about a missing `return`:

```cpp
int open_or_throw(const std::string& path) {
  const int fd = open(path.c_str(), O_RDONLY);
  if (fd >= 0) return fd;
  nk::throw_errno("open " + path);
}
```

**A wrong version people write:** `std::system_category()` in place of `std::generic_category()`. On Linux you will hardly notice, because both read the number as an `errno` value and give the same text. The course settles on one of them so that every error looks the same to the code that catches it. The test checks the category's name.

**A wrong way to use it:** printing first, then calling `throw_errno`. The function reads `errno` when it is called. If printing has changed it by then, you report the wrong reason. Make the call the first thing after the failure. Strictly speaking, building the text `"open " + path` also comes in between, and it may ask for heap memory. On the Pi that leaves `errno` alone unless memory runs out, so the course accepts it.

## TODO 2: operator bool

```cpp
explicit operator bool() const noexcept { return fd_ >= 0; }
```

**Wrong versions:** `return fd_;` or `return fd_ != 0;`. In both, -1 counts as "yes" and 0 as "no": exactly the wrong way round. `fd_ > 0` is more treacherous. It works in every normal run, until someone starts the program with standard input closed. Then the first `open` returns 0, and an owner that believes it is empty never closes it. The test named "descriptor 0 is a real descriptor" uses that number for this reason.

You met the same question with `std::optional`: "is something there?" is different from "is it non-zero?".

## TODO 3: release

```cpp
int release() noexcept { return std::exchange(fd_, -1); }
```

`std::exchange` stores -1 and returns the old value. Written out, it is three lines:

```cpp
const int old = fd_;
fd_ = -1;
return old;
```

**A wrong version:** `return fd_;`. The number goes out, but the object keeps it too. Now there are two owners. In the tests, this mistake shows up in four places at once, because the move functions are built on `release`. When several tests fail together, begin with the lowest TODO number.

Read the name literally: release *lets go*. It does not close. If you call `fd.release();` and ignore the result, you have written a leak. You need it rarely, for example when a C function takes the descriptor over from you.

## TODO 4: reset

```cpp
void reset(int fd = -1) noexcept {
  const int old = std::exchange(fd_, fd);
  // close() is never retried: on Linux the descriptor is gone even when close() reports EINTR,
  // so a retry could close a descriptor that another thread has just opened.
  if (old >= 0 && old != fd) ::close(old);
}
```

All rules about closing live here, and nowhere else in the class. Go through the cases:

| Call | `old` | `fd` | What happens |
|---|---|---|---|
| owns 5, `reset()` | 5 | -1 | closes 5, now empty |
| owns 5, `reset(7)` | 5 | 7 | closes 5, now owns 7 |
| empty, `reset(7)` | -1 | 7 | closes nothing, now owns 7 |
| owns 5, `reset(5)` | 5 | 5 | closes nothing, still owns 5 |
| empty, `reset()` | -1 | -1 | nothing |

**Wrong version 1:** leaving out `old != fd`. Then `reset(5)` on an owner of 5 closes 5 and keeps the number: a stale number, and this time the owner itself holds it.

**Wrong version 2:** being thorough.

```cpp
while (::close(old) != 0 && errno == EINTR) {}   // do not do this
```

`EINTR` means "interrupted", and for `read` or `write`, trying again is a sensible reaction. For `close` on Linux it is not. The descriptor is gone after the first call, whatever `close` reports. A second call either fails, or closes a file that another part of the program has just opened. The test makes `close` claim that it was interrupted, and counts the calls: "was closed 2 times".

Is it right to throw the result of `close` away? For a sensor or a file you only read, yes. When you write data that must not be lost, an error can show up late. Module 20 deals with that *before* closing, because a destructor has no good way to report anything.

## TODO 5: the destructor

```cpp
~UniqueFd() { reset(); }
```

`reset()` already means "close if you own something".

**A wrong version:** `~UniqueFd() { ::close(fd_); }`. It looks fine, and in the simple case it is. But every moved-from object ends with -1 inside, so the program calls `close(-1)` again and again. The kernel answers "Bad file descriptor", and nothing worse happens. Still, those failing calls hide the real ones when you search a trace with `strace`. The test "an empty object never calls close()" is strict about it.

## TODO 6: move construction

```cpp
UniqueFd(UniqueFd&& other) noexcept : fd_(other.release()) {}
```

One expression does both halves of a handover: it takes the number and empties the source.

**The wrong version nearly everybody writes once:**

```cpp
UniqueFd(UniqueFd&& other) noexcept : fd_(std::move(other.fd_)) {}
```

It has `std::move` in it, so it looks like a move. But moving an `int` copies it, and the source keeps the number. The test says so: "after the move the source still holds 3, expected -1. Moving an int only copies it". The compiler's own version, written as `= default`, would do the same thing. That is why a class with a raw `int` resource needs these functions written by hand.

The last test shows what it leads to. A vector of 100 owners grows, and moves its elements to larger blocks on the way. With the wrong version, the hollowed-out originals close descriptors that the new elements still own.

## TODO 7: move assignment

```cpp
UniqueFd& operator=(UniqueFd&& other) noexcept {
  if (this != &other) reset(other.release());
  return *this;
}
```

From the inside out: `other.release()` empties the source and returns its number. `reset(...)` closes what this object owned and stores the new number. `return *this` lets assignments be chained, as for every other type.

**Wrong version 1:** `fd_ = other.release();`. The target's old descriptor is overwritten without being closed. No error, no crash, one leak per assignment. The test: "was not closed by the assignment (a leak)".

**Wrong version 2:** `reset(); fd_ = other.release();` without the `if`. Follow a self-move through it. `reset()` closes the descriptor and stores -1. Then `release()` returns -1. The object has destroyed itself.

Something to notice: our one-line version would survive a self-move even without the `if`. `release()` empties the object first, so `reset` finds nothing to close and puts the number back. We keep the check all the same. It says openly what the reader would otherwise have to work out, and it costs nothing worth measuring.

## What you did not have to write

```cpp
explicit UniqueFd(int fd = -1) noexcept : fd_(fd) {}

UniqueFd(const UniqueFd&) = delete;
UniqueFd& operator=(const UniqueFd&) = delete;

int get() const noexcept { return fd_; }
```

The deleted copies prevent the second owner. `explicit` on the constructor prevents an accidental owner: a function that takes a `UniqueFd` cannot be called with a plain `3`. The default value -1 is what makes `nk::UniqueFd fd;` an empty object, which later classes use for a member that is filled in afterwards.

## The whole class

Put together, without the comments that explain each rule:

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

Count the calls to `::close`: one. Every descriptor this class closes goes through that line. If there were ever a mistake in how we close, there would be one place to repair.

If you come from C#, compare this with a class that implements `IDisposable`. There, a flag called something like `disposed` guards against closing twice, and each user has to remember `using`. Here, -1 is the flag, and the closing brace remembers.

## Where these headers go next

- **Module 03** opens the Pi's pins through a file in `/dev`. The chip and each requested line are descriptors, so `UniqueFd` closes them. The LED class starts with an empty `UniqueFd` member and move-assigns the real one into it: TODO 7 at work.
- **Module 07** has `tcp_connect` return a `UniqueFd`. A conversation across the network ends exactly when its owner does.
- **Module 08** returns a descriptor together with the visitor's address, in a small struct. The struct can be moved without a line of extra code, because its members can.
- **`throw_errno`** appears after almost every system call from now on. You write what you were doing, and the reason comes along by itself.

And one habit goes with them. When you see `int fd` in a parameter list, read "borrowed". When you see `UniqueFd`, read "owner". The compiler checks the second for you. The first stays a promise between you and the next reader.
