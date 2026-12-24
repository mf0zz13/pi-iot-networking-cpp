# The destructor closes it: RAII and exceptions

**Where we are.** Lesson 1 ended with a question: who is responsible for closing descriptor 3? In module 01 the answer was "you, on every way out of the function". A function with four `return` lines needs four `close` calls. This lesson hands the job to the compiler.

## A hotel key card

In many hotel rooms the lights only work while your key card sits in a slot by the door. You cannot leave the lights on, because taking the card to leave the room switches them off. Nobody has to remember anything. The rule is built into leaving.

C++ has such a rule: when an object's life ends, the compiler runs a special member function of its class, the **destructor**.

> **Key term — destructor:** the member function named `~ClassName()`. It has no parameters and no return value. The compiler calls it when the object's life ends. You almost never call it yourself.

For a local variable, that moment is the closing brace of its block. If a block has several objects, they are destroyed in the reverse order of their creation. An object's members are destroyed right after its own destructor has run.

## Tie the resource to an object

Now combine two facts. A constructor always runs at the start of an object's life, and a destructor at its end. So: take the resource in the constructor, and give it back in the destructor.

> **Key term — RAII:** "resource acquisition is initialisation". An unfriendly name for a simple habit: an object owns a resource, and the object's lifetime is the time the resource is held.

"Resource" means anything you must give back: heap memory, a descriptor, later a lock or an encrypted connection. `std::vector` does this for heap memory.

```text
{
  FdGuard fd(open(...));   constructor: now I own it
  ...
  if (bad) return;  ------+
  ...                     |
  throw ...;  ------------+
  ...                     |
}  -----------------------+--> ~FdGuard(): close(fd)
```

Every way out of the block passes through the destructor. That includes a way out you have not met in this course yet: the exception.

## Exceptions, and an error that carries errno

In module 01 each failed call needed its own `if`, and `errno` had to be carried back to `main` by hand. An **exception** does the carrying. `throw` creates an error object and leaves the function at once. C++ then goes back through the callers, one by one, until it finds a `catch` for that type.

On the way it destroys every local object in every function it leaves. This is called **stack unwinding**, and it is why RAII and exceptions belong together.

For failed system calls the standard library has a ready-made type, `std::system_error`, from the header `<system_error>`:

```cpp
throw std::system_error(errno, std::generic_category(), "open " + path);
```

| Part | Meaning |
|---|---|
| `errno` | which error it was, as a number |
| `std::generic_category()` | how to read the number: as an `errno` value |
| `"open " + path` | what you were doing |

The catcher gets it all back. `e.what()` is a text such as `open /x: No such file or directory`. `e.code().value()` is the number. And `e.code() == std::errc::no_such_file_or_directory` compares by name, without a magic number.

> **Common mistake:** Doing something between the failed call and the `throw`, such as printing. Many library calls may change `errno`. Throw first, print where you catch.

## See it in C++

`demos/guard.cpp` does a job that always fails: it opens the folder `/tmp` and tries to read a byte from it. A folder can be opened, but `read` refuses.

```cpp
// The same job twice: closing by hand, then letting a destructor do it.
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#include <iostream>
#include <string>
#include <system_error>

// Opens a file or throws. std::system_error carries the errno value to whoever catches it.
int open_or_throw(const std::string& path) {
  const int fd = open(path.c_str(), O_RDONLY);
  if (fd < 0) throw std::system_error(errno, std::generic_category(), "open " + path);
  return fd;
}

// Reads one byte or throws. A folder can be opened, but reading it fails.
void read_one_byte(int fd) {
  char byte = 0;
  if (read(fd, &byte, 1) < 0) throw std::system_error(errno, std::generic_category(), "read");
}

void by_hand(const std::string& path) {
  const int fd = open_or_throw(path);
  read_one_byte(fd);  // throws: the next line never runs
  close(fd);
}

class FdGuard {
 public:
  explicit FdGuard(int fd) : fd_(fd) {}  // acquire: from now on this object owns fd
  ~FdGuard() {                           // release: runs on every way out of the scope
    std::cout << "  ~FdGuard closes " << fd_ << "\n";
    close(fd_);
  }
  FdGuard(const FdGuard&) = delete;             // lesson 3 explains these two lines
  FdGuard& operator=(const FdGuard&) = delete;
  int get() const { return fd_; }

 private:
  int fd_;
};

void with_guard(const std::string& path) {
  const FdGuard fd(open_or_throw(path));
  read_one_byte(fd.get());
}

// The kernel always hands out the lowest free number, so a rising number means a leak.
int next_free_fd() {
  const int fd = open_or_throw("/dev/null");
  close(fd);
  return fd;
}

int main() {
  std::cout << "next free descriptor: " << next_free_fd() << "\n";
  for (int i = 0; i < 3; ++i) {
    try {
      by_hand("/tmp");
    } catch (const std::system_error& e) {
      std::cout << "by_hand:    " << e.what() << ", next free: " << next_free_fd() << "\n";
    }
  }
  for (int i = 0; i < 3; ++i) {
    try {
      with_guard("/tmp");
    } catch (const std::system_error& e) {
      std::cout << "with_guard: " << e.what() << ", next free: " << next_free_fd() << "\n";
    }
  }
  try {
    with_guard("/no/such/file");
  } catch (const std::system_error& e) {
    std::cout << "code " << e.code().value() << ", missing file? " << std::boolalpha
              << (e.code() == std::errc::no_such_file_or_directory) << "\n";
  }
  return 0;
}
```

- `by_hand` looks correct. It opens, reads and closes. But `read_one_byte` throws, so `close` is never reached.
- `with_guard` has no `close` at all. The destructor of `FdGuard` does it while the exception passes through.
- `explicit` before the constructor means: never turn an `int` into an `FdGuard` silently. Without it, calling a function that expects an `FdGuard` with a plain `3` would compile, and close descriptor 3 at the end.
- `: fd_(fd)` is the member initialiser list. It sets the member before the constructor's body starts.
- The two `= delete` lines forbid copying. After lesson 1 you can guess why. Lesson 3 goes into it.
- `next_free_fd` is our leak detector. The kernel hands out the lowest free number, so if that number climbs, something stayed open.
- We catch with `const std::system_error&`: a reference, so the exception is not copied.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m02/guard
next free descriptor: 3
by_hand:    read: Is a directory, next free: 4
by_hand:    read: Is a directory, next free: 5
by_hand:    read: Is a directory, next free: 6
  ~FdGuard closes 6
with_guard: read: Is a directory, next free: 6
  ~FdGuard closes 6
with_guard: read: Is a directory, next free: 6
  ~FdGuard closes 6
with_guard: read: Is a directory, next free: 6
code 2, missing file? true
```

The first three lines climb: 4, 5, 6. Each failed call leaked a descriptor, and nobody was told. With the guard the number stays at 6, because the three from before are still lost.

Look at the order, too. `~FdGuard closes 6` appears **before** the line printed in `catch`. By the time your error handling runs, the cleaning up is done.

The last attempt never printed `~FdGuard`. `open_or_throw` threw before the guard existed. No object, no destructor, and nothing to close.

> **Pi 4B limit:** A process normally may have 1024 descriptors open; `ulimit -n` shows the limit. A device that leaks one per failed reading, and fails once a minute, stops working after 17 hours. That is long enough to pass every test on your desk.

## What a destructor cannot do

- **It must not throw.** If a destructor throws, the program is ended on the spot. So `~FdGuard` cannot report a failed `close`. When a failure at the end matters, check it before the object ends.
- **It runs only if somebody catches.** If no `catch` fits, the program is stopped, and the cleaning up may be skipped. Put one `catch` in `main`.
- **It does not run after `exit()`.** That function ends the process without leaving your blocks. Use `return`.

When a process ends, the kernel closes its descriptors. That saves short programs. Yours will run for months.

> **Coming from C#:** A destructor looks like a C# finalizer, `~Name()`, but it is closer to `Dispose`.
>
> | | C# finalizer | C# `using` | C++ destructor |
> |---|---|---|---|
> | When | some day, chosen by the garbage collector | end of the block | end of the block |
> | Who must remember | nobody | every caller | nobody |
> | Runs during an exception | not tied to it | yes | yes, once it is caught |
>
> In C# a caller can forget `using`. In C++ there is nothing to write, so there is nothing to forget.

> **On the bench:** Watch it from outside with `strace`, as in module 01: `strace -e trace=openat,close ./build/m02/guard`. In the first half, each `openat` of `"/tmp"` is followed directly by the next `openat`. In the second half, it is followed by a `close` with the same number.

## Check yourself

1. A block creates `FdGuard a(...)`, then `FdGuard b(...)`, then reaches its closing brace. Which one is closed first?

<details><summary>Answer</summary><code>b</code>. Objects are destroyed in the reverse order of their creation. That way, a later object may safely use an earlier one until its own end.</details>

2. Why does the demo pass `errno` into the exception instead of letting the catcher read `errno`?

<details><summary>Answer</summary>Between <code>throw</code> and <code>catch</code>, destructors run. They call <code>close</code>, print, and may change <code>errno</code>. The exception carries a copy taken in time.</details>

3. Your constructor opens a file, finds the content unusable and throws. Does this object's destructor run?

<details><summary>Answer</summary>No. The object was never completely built, so it has no life to end. Its finished members are destroyed, though. A member that is a guard would close the file; a plain <code>int</code> would not.</details>

## Recap

- A destructor runs at a known line: the end of the object's life, on every way out.
- RAII: acquire in the constructor, release in the destructor. Then no path can forget.
- `std::system_error` carries `errno` and your own text to one `catch`, and everything on the way is cleaned up.

`FdGuard` is safe, but stiff. You cannot create one, check it and then return it from a function, or keep several in a growing vector. It cannot leave the block it was born in. Next, ownership learns to travel.
