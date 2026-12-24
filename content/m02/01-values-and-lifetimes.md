# Copies, names and numbers: where your objects live

**Where we are.** In module 01 you opened files and got back a **file descriptor**, a small number that stands for something the kernel holds open for you. You had to close it by hand, on every way out of the function. This module builds a type that does it for you. First you need to know exactly what C++ does when you write `b = a`, because for a descriptor the answer is dangerous.

## A cloakroom ticket

You hand in your coat and get ticket 3. You may write "3" on a second piece of paper, but that does not make a second coat. If somebody collects the coat with one ticket, the other becomes a wrong number. Later the cloakroom gives number 3 to a stranger, and now your old paper points at the stranger's coat.

A descriptor is that ticket. C++ will copy the number as often as you like. The kernel knows nothing about your copies.

## A variable is the object

In C++, a variable of a class type is the object itself. It is not a pointer to an object somewhere else. This is called **value semantics**.

> **Key term — value semantics:** `b = a` makes `b` an independent copy of `a`. Changing one never changes the other.

> **Coming from C#:** A C++ `class` behaves like a C# `struct`: assignment and passing to a function copy the whole object. In C#, `var b = a;` with a class gives two names for one object. In C++ you ask for that with `&`: `Settings& same = a;`. The C++ keywords `class` and `struct` differ only in what is public by default.

So a function parameter has three common forms:

| You write | The function gets | Use it for |
|---|---|---|
| `Settings s` | its own copy | small things, or when it needs its own |
| `Settings& s` | your object, may change it | "fill this in for me" |
| `const Settings& s` | your object, may only read it | large things such as strings |

A reference is another name for an object that already exists. It cannot be empty, and it cannot be redirected to another object later.

## Stack and heap

Every function call gets a piece of memory for its local variables. These pieces are piled on each other, so this memory is called the **stack**. When the function returns, its piece is gone, and so are the variables in it.

The **heap** is memory you ask for while the program runs. It stays yours until it is given back, no matter which function returns.

```text
 stack (goes away with the function)     heap
+-------------------------------+
| Settings a                    |
|   path     [address, size] ---+---> "a long path..."
|   samples  5                  |
+-------------------------------+
| vector<char> buffer           |
|   [address, size, room] ------+---> 1,000,000 chars
+-------------------------------+
```

You have used the heap already without noticing. A `std::vector` is a small object on the stack that owns a block of heap memory. When the vector's life ends, it gives the block back. Copy the vector, and the copy gets its own block. Keep that pattern in mind: *a small object that owns something elsewhere*. We are about to build one whose "elsewhere" is the kernel.

> **Pi 4B limit:** The stack is small. `ulimit` is a command built into the shell that shows the limits of your programs. `ulimit -s` prints the one for the stack, in units of 1024 bytes: 8192, so 8 MB. A local `char buffer[4096]` is fine. A local array of 10 million bytes crashes the program, even though the Pi has gigabytes of memory. Large buffers belong in a `std::vector`.

## Lifetime

A local variable lives from its declaration to the closing brace of the block it is in. That rule is exact, and you can point at the line where it happens. There is no garbage collector in C++. Nothing looks for unused objects later. Things end at the brace, or not at all.

This gives the first C++ trap: never return a reference to a local variable. The object is gone before the caller can use it. Return the object itself.

## See it in C++

The first demo, `demos/copies.cpp`, shows copies, references and the stack part of a vector:

```cpp
// Where objects live, and what "=" does to them in C++.
#include <iostream>
#include <string>
#include <vector>

struct Settings {
  std::string path;
  int samples;
};

void change_a_copy(Settings s) { s.samples = 100; }
void change_the_original(Settings& s) { s.samples = 100; }

int main() {
  Settings a{"/tmp/log.csv", 5};  // the object itself is on the stack, not a pointer to it
  Settings b = a;                 // a second, independent object
  b.samples = 9;
  std::cout << "a.samples = " << a.samples << ", b.samples = " << b.samples << "\n";

  Settings& same = a;  // not an object: a second name for a
  same.samples = 7;
  std::cout << "after changing 'same': a.samples = " << a.samples << "\n";

  change_a_copy(a);
  std::cout << "after change_a_copy: " << a.samples << "\n";
  change_the_original(a);
  std::cout << "after change_the_original: " << a.samples << "\n";

  std::vector<char> buffer;  // a small object on the stack...
  std::cout << "empty vector:       " << sizeof buffer << " bytes on the stack\n";
  buffer.resize(1'000'000);  // ...whose characters live on the heap
  std::cout << "a million elements: " << sizeof buffer << " bytes on the stack, "
            << buffer.size() << " on the heap\n";
  return 0;
}
```

- `Settings b = a;` copies the string and the number. Changing `b` leaves `a` alone.
- `Settings& same = a;` creates no object. Changing `same` changes `a`.
- `change_a_copy(a)` works on its own copy and throws it away. The two functions differ by one `&`.
- `sizeof` tells you how many bytes the object itself takes. The vector needs 24 bytes before and after it grows. The million characters are elsewhere.

The second demo, `demos/stale_number.cpp`, copies a descriptor:

```cpp
// A copied descriptor number goes stale, and then points at somebody else's file.
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#include <cstring>
#include <iostream>

void report(const char* what, int result) {
  const int error = errno;  // printing may overwrite errno, so save it first
  std::cout << what << ": " << result;
  if (result < 0) std::cout << " (" << std::strerror(error) << ")";
  std::cout << "\n";
}

int main() {
  const int sensor = open("/dev/zero", O_RDONLY);
  const int copy = sensor;  // copies the number, not the open file
  report("sensor", sensor);
  report("copy  ", copy);

  char byte = 0;
  report("close(sensor)", close(sensor));
  report("read(copy)", static_cast<int>(read(copy, &byte, 1)));

  const int log = open("/dev/null", O_WRONLY);  // a different file altogether
  report("log   ", log);
  report("close(copy)", close(copy));  // "tidying up" a number we no longer own
  report("write(log)", static_cast<int>(write(log, "x", 1)));
  return 0;
}
```

`/dev/zero` and `/dev/null` are files that always exist on Linux. The first gives endless zero bytes, the second swallows whatever you write.

Before you run it, follow the numbers yourself. The kernel always hands out the lowest free number. What will `log` be?

## Run it

```text
pi@sentinel:~/course/code $ cmake -S m02-systems-cpp -B build/m02
pi@sentinel:~/course/code $ cmake --build build/m02 -j2
pi@sentinel:~/course/code $ ./build/m02/copies
a.samples = 5, b.samples = 9
after changing 'same': a.samples = 7
after change_a_copy: 7
after change_the_original: 100
empty vector:       24 bytes on the stack
a million elements: 24 bytes on the stack, 1000000 on the heap
pi@sentinel:~/course/code $ ./build/m02/stale_number
sensor: 3
copy  : 3
close(sensor): 0
read(copy): -1 (Bad file descriptor)
log   : 3
close(copy): 0
write(log): -1 (Bad file descriptor)
```

Read the second output as a story:

1. `sensor` and `copy` are both 3. There is one open file and two pieces of paper.
2. We close through `sensor`. Reading through `copy` fails with "Bad file descriptor". Annoying, but at least it is honest.
3. We open the log. Number 3 is free, so the log gets number 3.
4. Someone tidies up by closing `copy`. That **succeeds**. It closes the log.
5. Writing to the log fails, in a part of the program that did nothing wrong.

Step 4 is the dangerous one. No call reported an error there. In module 07, descriptors will also stand for network conversations, and the same mistake would cut off the wrong one.

> **Common mistake:** Closing twice "to be safe". The second `close` is safe only as long as nobody has opened anything in between. In a program that runs for months, somebody will have.

The cause is not `close`. The cause is that nothing in the program says who is responsible for number 3. We call that responsibility **ownership**: the owner is the one part of the program that must close it, once.

> **On the bench:** Run `ls -l /proc/self/fd` on the Pi. It lists the open descriptors of the `ls` program itself. `/proc/self` is a folder in which the kernel describes whichever process is asking.

## Check yourself

1. `Settings c = a; c.path = "x";`: what is `a.path` afterwards? And in C#, if `Settings` were a class?

<details><summary>Answer</summary>In C++, unchanged: <code>c</code> is a separate object with its own string. In C#, <code>c</code> and <code>a</code> would name the same object, so <code>a.path</code> would be "x".</details>

2. A `struct Log { int fd; };` is copied. How many open files are there now?

<details><summary>Answer</summary>One. The copy duplicates the number. The kernel is not told, so there is still one open file, now with two objects that both seem responsible for it.</details>

3. In the demo, why did `close(copy)` succeed although the sensor was closed already?

<details><summary>Answer</summary>Because the kernel had given number 3 to the log. <code>close</code> only sees the number, and number 3 was open.</details>

## Recap

- A C++ variable is the object. `=` copies it, and `&` gives an existing object another name.
- Locals live on the stack and end at the closing brace. Heap memory needs an owner, such as a vector.
- Copying a descriptor copies a number. Without a clear owner, someone closes too early, too late or twice.

A vector gives its heap memory back exactly at the closing brace. Next you learn how it does that, and make a descriptor do the same.
