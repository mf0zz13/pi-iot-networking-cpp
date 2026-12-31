# The closing brace cleans up: lifetimes and destructors

**Where we are.** Lesson 1 ended with a question: who is responsible for closing descriptor 3? In module 01 the answer was "you". `read_millidegrees` had four `return` lines and only one `close`, because every path after a successful `open` went through that line. Now suppose somebody adds a new `return` between the two. The file stays open on that path, and the compiler gives no warning. This lesson hands the job to the compiler.

## A hotel key card

In many hotel rooms the lights only work while your key card sits in a slot by the door. You can't leave the lights on, because you take the card with you when you go. Nobody has to remember anything. The rule is built into leaving.

C++ has such a moment for every object. A local variable lives from its declaration to the closing brace of the block it is in. You can point at the line where it ends. There is no garbage collector that comes by later.

> **Key term — destructor:** the member function named `~ClassName()`. It has no parameters and no return value. The compiler calls it when the object's life ends. You almost never call it yourself.

If a block has several objects, they end in the **reverse** order of their creation. That way a later object can safely use an earlier one until its own end.

## See it in C++

`demos/closing_brace.cpp` has a class that reports its own beginning and end:

```cpp
// When does an object end? At a line that you can point to.
#include <iostream>
#include <string>
#include <vector>

// Reports the beginning and the end of its own life.
class Witness {
 public:
  explicit Witness(const std::string& name) : name_(name) {
    std::cout << "  " << name_ << " begins\n";
  }
  ~Witness() { std::cout << "  " << name_ << " ends\n"; }

 private:
  std::string name_;
};

void visit(bool leave_early) {
  const Witness first("first");
  const Witness second("second");
  if (leave_early) {
    std::cout << "  return\n";
    return;
  }
  const Witness third("third");
  std::cout << "  last line\n";
}

int main() {
  std::cout << "visit, to the end:\n";
  visit(false);
  std::cout << "visit, leaving early:\n";
  visit(true);

  std::vector<char> buffer;  // a small object on the stack...
  std::cout << "empty vector:       " << sizeof buffer << " bytes on the stack\n";
  buffer.resize(1'000'000);  // ...whose elements live on the heap
  std::cout << "a million elements: " << sizeof buffer << " bytes on the stack, "
            << buffer.size() << " on the heap\n";
  return 0;
}
```

`: name_(name)` is the **member initialiser list**. It gives a member its first value before the body of the constructor starts. `explicit` means that a text is never turned into a `Witness` silently; you will see below why that matters. The vector part belongs to the next section.

```text
pi@sentinel:~/course/code $ ./build/m02/closing_brace
visit, to the end:
  first begins
  second begins
  third begins
  last line
  third ends
  second ends
  first ends
visit, leaving early:
  first begins
  second begins
  return
  second ends
  first ends
empty vector:       24 bytes on the stack
a million elements: 24 bytes on the stack, 1000000 on the heap
```

`visit` contains no line that cleans up. In the second run, `third` never began, so it does not end either. The compiler keeps the books.

## Small object, large possession

You have relied on destructors all along. Each function call gets a piece of memory for its local variables. These pieces are piled on each other, so this memory is called the **stack**, and a piece is gone when its function returns. The **heap** is memory that you ask for while the program runs. It stays taken until somebody gives it back.

```text
 stack (goes with the function)     heap (stays until returned)
+------------------------------+
| vector<char> buffer          |
|   [address, size, room] -----+---> 1,000,000 chars
+------------------------------+
```

A `std::vector` is a small object on the stack, 24 bytes on the Pi, that owns a block of the heap. Its destructor gives the block back. You never had to think about it.

Now replace "block of the heap" with "open file". The pattern is the same: take the thing in the constructor, give it back in the destructor.

> **Key term — RAII:** "resource acquisition is initialisation". An unfriendly name for a simple habit: an object owns a resource, and the object's lifetime is the time for which the resource is held. A resource is anything that must be given back.

> **Pi 4B limit:** The stack is small. `ulimit -s` shows its limit in units of 1024 bytes: 8192, so 8 MB. A local `char buffer[4096]` is fine. A local array of 10 million bytes crashes the program, although the Pi has gigabytes of memory. Large buffers belong in a `std::vector`.

## A guard for a descriptor

`demos/guard.cpp` does the same small job twice, reading the first byte of a file. The first version looks like module 01, and has a bug that module 01 warned about. This is the heart of the program:

```cpp
// Stores the first byte of a file in `byte`. False if that does not work.
bool first_byte_by_hand(const std::string& path, char& byte) {
  const int fd = open(path.c_str(), O_RDONLY);
  if (fd < 0) return false;
  if (read(fd, &byte, 1) != 1) return false;  // the bug: no close() on this way out
  close(fd);
  return true;
}

class FdGuard {
 public:
  explicit FdGuard(int fd) : fd_(fd) {}  // from now on this object owns fd
  ~FdGuard() {                           // runs on every way out of the block
    if (fd_ >= 0) close(fd_);            // -1 means that open() failed: nothing to close
  }
  FdGuard(const FdGuard&) = delete;  // lesson 4 explains these two lines
  FdGuard& operator=(const FdGuard&) = delete;
  int get() const { return fd_; }

 private:
  int fd_;
};

bool first_byte_with_guard(const std::string& path, char& byte) {
  const FdGuard fd(open(path.c_str(), O_RDONLY));
  if (fd.get() < 0) return false;
  return read(fd.get(), &byte, 1) == 1;
}
```

- `first_byte_with_guard` has no `close` at all. It has two ways out, and the closing brace is on both.
- The guard may hold -1, the answer of a failed `open`. Then there is nothing to close. `>= 0` is the right question, because 0 is a real descriptor.
- `int get() const`: the `const` after the parentheses belongs to the function. It promises that `get` only looks at the object and changes nothing. That is why we may call it on `fd`, which is declared `const` itself.
- `explicit` again: without it, a function that expects an `FdGuard` could be called with a plain `3`. The compiler would build a guard on the way, and descriptor 3 would be closed at the end of that call.

The rest of the program calls each version three times on the folder `/tmp`. A folder can be opened, but `read` refuses. After each call it opens `/dev/null`, notes the number and closes it again. The kernel gives out the lowest free number, so if this number climbs, something has stayed open.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m02/guard
next free descriptor: 3
by hand,    next free: 4
by hand,    next free: 5
by hand,    next free: 6
with guard, next free: 6
with guard, next free: 6
with guard, next free: 6
```

Each call by hand lost a descriptor, and nobody was told. With the guard the number stays at 6: the three from before are still lost, but no more are added.

> **Pi 4B limit:** A process may normally have 1024 descriptors open; `ulimit -n` shows the limit. A device that leaks one per failed reading, and fails once a minute, stops working after 17 hours. That is long enough to pass every test on your desk.

> **Coming from C#:** A destructor looks like a C# finalizer, but it does the work of `Dispose`.
>
> | | C# finalizer | C# `using` | C++ destructor |
> |---|---|---|---|
> | When | some day, chosen by the garbage collector | end of the block | end of the block |
> | Who must remember | nobody | every caller | nobody |
>
> In C# a caller can forget `using`. In C++ there is nothing to write, so there is nothing to forget.

> **Common mistake:** Ending the program with `exit(1)` from deep inside. `exit` stops the process without leaving your blocks, so the destructors of your local objects do not run. Return to `main` instead.

> **On the bench:** Watch the guard from outside, as in module 01: `strace -e trace=openat,close ./build/m02/guard`. In the first half, each `openat` of `"/tmp"` is followed by the next `openat`. In the second half, it is followed directly by a `close` with its own number.

## Check yourself

1. A block creates `FdGuard a(...)` and then `FdGuard b(...)`. Which file is closed first at the brace?

<details><summary>Answer</summary>The one of <code>b</code>. Objects end in the reverse order of their creation.</details>

2. You add a third `return` to `first_byte_with_guard`. What else do you have to change?

<details><summary>Answer</summary>Nothing, if the return stands below the line that creates the guard. The guard ends on that way out as well.</details>

3. A class has a member `std::vector<char>` and no destructor of its own. Who frees the characters when such an object ends?

<details><summary>Answer</summary>The vector's destructor. When an object ends, its members end too. If the object has a destructor of its own, that one runs first.</details>

## Recap

- An object ends at a line you can point to, and its destructor runs there, on every way out.
- RAII: take the resource in the constructor, give it back in the destructor.
- A small object that owns something elsewhere is the pattern behind `std::vector`, and now behind your descriptors.

`first_byte_with_guard` still answers only "true" or "false". When it fails, nobody learns why. In module 01 you handed `errno` to `complain` by hand, in the function where the call failed or, for `write_all`, in its caller. Everyone above got only a `false` or a `CopyResult`. In the next lesson the reason itself travels up, to the place that can act on it.
