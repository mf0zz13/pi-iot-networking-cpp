# Errors that carry their reason: exceptions

**Where we are.** With the guard from lesson 2, a function cleans up by itself on every way out. But it could only return `false`, and the reason for the failure was lost. In module 01 you handed `errno` to `complain` by hand, at most one function above the failure. From there only a `false` or a `CopyResult` went up, and every function on the way to `main` had to check it or pass it on. This lesson replaces that chain.

## An alarm instead of a chain of notes

Somebody on the fourth floor smells smoke. They could hand a note to the third floor, which hands one to the second, and so on. If one floor forgets, nobody comes. A fire alarm goes straight to the person whose job it is to react.

An **exception** is that alarm. `throw` creates an error object and leaves the function at once. C++ goes back through the callers, one by one, until it finds a `catch` that accepts this type of object. The functions in between need no code for it.

On the way back, every local object in every function that is left ends as usual, and its destructor runs.

> **Key term — stack unwinding:** leaving one function after the other because of an exception, and destroying their local objects on the way.

This is why RAII and exceptions belong together. A `close(fd)` that you wrote by hand is skipped when an exception passes. A destructor is not.

```text
 main                try { ... } catch       <-- lands here
  |  calls                                       ^
 show_first_byte     FdGuard fd      ~FdGuard runs
  |  calls                                       ^
 read_one_byte       throw  ---------------------+
```

This is the run that you will see below, with the folder `/tmp`. A folder can be opened, but `read` refuses.

```visual
file: error-goes-up.html
caption: One event per step. Watch descriptor 3 while the error is on its way up.
text: On the left is what the program does: the functions main, show_first_byte and read_one_byte, one below the other, and what the program prints. main has a place for the catch, and show_first_byte has a place for its guard fd. On the right is what the kernel holds open, which is descriptor 3 or nothing. There are seven steps.
  Step 1: main calls show_first_byte with the path /tmp.
  Step 2: the folder is opened. The kernel holds it as descriptor 3, and the guard fd in show_first_byte owns it.
  Step 3: show_first_byte calls read_one_byte with the number 3.
  Step 4: read returns -1, because /tmp is a folder. throw creates an error object with the text "read: Is a directory".
  Step 5: read_one_byte is left at once, and the error goes up to show_first_byte. There is no catch.
  Step 6: before the error goes on, the guard ends. Its destructor closes descriptor 3, which is free now, and "~FdGuard closes 3" is printed.
  Step 7: show_first_byte is left. The catch in main receives the error, and "caught: read: Is a directory" is printed. The cleaning up was done before that.
  The picture is a simulation of the run with /tmp below.
```

## The object that carries errno

For failed system calls the standard library has a ready-made type, `std::system_error`, from the header `<system_error>`. You give it three things:

| Part | Meaning |
|---|---|
| `error` | the saved `errno`: which error it was |
| `std::generic_category()` | how to read this number: as an `errno` value |
| `"open " + path` | what you were doing |

The catcher gets it all back. `e.what()` is a text such as `open /x: No such file or directory`. `e.code().value()` is the number. And `e.code() == std::errc::no_such_file_or_directory` compares by name, so you need no magic number.

Not every failure has an `errno`. An empty file is no error for the kernel, but it may be one for you. For those cases there is `std::runtime_error`, from `<stdexcept>`, which carries only a text.

Both are special kinds of `std::exception`. A `catch (const std::exception& e)` accepts either of them, and `e.what()` works for both.

## See it in C++

`demos/unwind.cpp` shows the first byte of four files. Three of them fail, each in its own way:

```cpp
// An error that carries its reason up to main, and what is cleaned up on its way.
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#include <iostream>
#include <stdexcept>
#include <string>
#include <system_error>

class FdGuard {
 public:
  explicit FdGuard(int fd) : fd_(fd) {}
  ~FdGuard() {
    std::cout << "  ~FdGuard closes " << fd_ << "\n";
    close(fd_);
  }
  FdGuard(const FdGuard&) = delete;
  FdGuard& operator=(const FdGuard&) = delete;
  int get() const { return fd_; }

 private:
  int fd_;
};

// Returns an open descriptor or does not return at all.
int open_or_throw(const std::string& path) {
  const int fd = open(path.c_str(), O_RDONLY);
  if (fd < 0) {
    const int error = errno;  // save it first: building the text below may change errno
    throw std::system_error(error, std::generic_category(), "open " + path);
  }
  return fd;
}

char read_one_byte(int fd) {
  char byte = 0;
  const ssize_t got = read(fd, &byte, 1);
  if (got < 0) throw std::system_error(errno, std::generic_category(), "read");
  if (got == 0) throw std::runtime_error("the file is empty");  // no errno to report here
  return byte;
}

// No if, no error code: a failure passes straight through this function.
void show_first_byte(const std::string& path) {
  const FdGuard fd(open_or_throw(path));
  const char byte = read_one_byte(fd.get());
  std::cout << "  first byte: " << byte << "\n";
}

int main() {
  for (const char* path : {"/etc/hostname", "/tmp", "/no/such/file", "/dev/null"}) {
    std::cout << path << "\n";
    try {
      show_first_byte(path);
    } catch (const std::system_error& e) {
      std::cout << "  caught: " << e.what() << "\n";
      if (e.code() == std::errc::no_such_file_or_directory) {
        std::cout << "  (error " << e.code().value() << ": check the spelling)\n";
      }
    } catch (const std::exception& e) {
      std::cout << "  caught, without errno: " << e.what() << "\n";
    }
  }
  return 0;
}
```

- `open_or_throw` either returns a good descriptor or does not return. Its caller has nothing to check, so this guard never holds -1.
- `errno` is saved **before** `"open " + path` is put together. Building a text calls library functions, and module 01's rule still holds: any call may change `errno`. In `read_one_byte` the text is a fixed one in quotes. Nothing is built, so `errno` can go in directly.
- We catch with `const … &`, so the error object is not copied.
- The order of the two `catch` blocks matters. The first one that fits is taken. With `std::exception` on top, the second would never be reached.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m02/unwind
/etc/hostname
  first byte: s
  ~FdGuard closes 3
/tmp
  ~FdGuard closes 3
  caught: read: Is a directory
/no/such/file
  caught: open /no/such/file: No such file or directory
  (error 2: check the spelling)
/dev/null
  ~FdGuard closes 3
  caught, without errno: the file is empty
```

Look at the order for `/tmp`: `~FdGuard closes 3` comes **before** `caught`. By the time your error handling runs, the cleaning up is done.

For `/no/such/file` there is no `~FdGuard` line. `open_or_throw` threw before the guard existed. An object whose constructor never finished has no life to end, so its destructor does not run. Here that is right: nothing was open.

It can also be wrong for you. Suppose a constructor opens a file into a plain `int` member, finds the content unusable and throws. The destructor of this object never runs, and the file stays open. Members that were finished do end, though. If the member is a guard and not an `int`, the file is closed.

## Three limits

- **A destructor must not throw.** If an exception tries to leave the destructor of a class like our guard, the program is ended on the spot. (C++ lets a class lift that ban. But if the destructor runs because of a first exception, a second one still ends the program.) So a guard can't report a failed `close`. When such a failure matters, close and check **before** the object ends. You will do that in the tutorial.
- **Somebody has to catch.** If no `catch` fits, the program is ended, and the cleaning up may be skipped. So put one `try` around the work in `main`.
- **Exceptions are for failures.** "The sensor file can't be opened" is one. "There is no new message yet" is an ordinary answer, and lesson 7 has a better tool for it.

This is what the second limit looks like. The program throws while one object is alive, and nobody catches:

```text
terminate called after throwing an instance of 'std::runtime_error'
  what():  nobody listens
Aborted
```

The destructor of that object should have printed a line. On our Pi it never ran. **An exception that nobody catches can skip all the cleaning up**, and with it everything you have built in this lesson.

> **Common mistake:** Catching an error, printing it, and carrying on as if nothing had happened. Catch where you can really do something about it. That is often only `main`, which prints the reason and returns 1.

> **Coming from C#:** `throw`, `try` and `catch` look the same. There is no `finally` in C++. What you would put there belongs in a destructor, so that it is written once and not in every function.

> **On the bench:** Make your Pi's own sensor fail: `./build/m02/borrow < /sys/class/thermal`. That is a folder, so you get `borrow: read: Is a directory` and exit code 1. The program is lesson 6's, and its `main` has the one `catch` you now know.

## Check yourself

1. Why does `open_or_throw` put `errno` into the exception? The catcher could read `errno` itself.

<details><summary>Answer</summary>Between <code>throw</code> and <code>catch</code>, destructors run. They call <code>close</code>, may print, and may change <code>errno</code>. The exception carries a copy that was taken in time.</details>

2. `show_first_byte` has a line `std::cout << "first byte: "…` at its end. Does it run when `read_one_byte` throws?

<details><summary>Answer</summary>No. The function is left at the call, and only the destructors of its finished local objects run.</details>

3. A constructor opens a file into a member of type `FdGuard` and then throws. Is the file closed?

<details><summary>Answer</summary>Yes. The object itself was never finished, so its own destructor does not run. But the member was finished, and it is destroyed. With an <code>int</code> member, the file would stay open.</details>

## Recap

- `throw` leaves functions until a `catch` fits, and destroys their local objects on the way.
- `std::system_error` carries a saved `errno` and your own text. `std::runtime_error` carries only a text. Both can be caught as `std::exception`.
- Destructors don't throw, and `main` holds one `catch`.

A function can now fail with a reason and leave nothing open. But look at `open_or_throw` again: it returns a bare `int`, and for a moment nobody owns that file. It could build the guard directly for its caller, with `return FdGuard(fd);`. But that is as far as our guard goes. Once it has a name, it can't be returned, stored in a list or handed to another owner: none of that compiles. Ownership has to learn to travel.
