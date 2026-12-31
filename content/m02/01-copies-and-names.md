# Copies, names and a number that goes stale

**Where we are.** In module 01 you opened files and got back **file descriptors**, small numbers that stand for something the kernel holds open for you. You closed every one by hand, and a single `return` between a successful `open` and its `close` would have been a leak. This module builds a type that closes by itself. The first step is to know exactly what C++ does when you write `b = a`, because for a descriptor the answer is dangerous.

## Before you start

Log in to the Pi, fetch what has changed in the course, and build this module. The first build takes between half a minute and a minute:

```text
pi@sentinel:~ $ git -C ~/course pull
pi@sentinel:~ $ cd ~/course/code
pi@sentinel:~/course/code $ cmake -S m02-systems-cpp -B build/m02
pi@sentinel:~/course/code $ cmake --build build/m02 -j2
```

What they print is left out here. The build has worked if it ends with a line that starts with `[100%]`. All commands of the lessons run in `~/course/code`. The sessions were recorded on a Raspberry Pi 4B. Temperatures, process numbers and addresses will differ on yours.

## A variable is the object

In C++, a variable of a class type is the object itself. It is not a pointer to an object somewhere else.

> **Key term — value semantics:** `b = a` makes `b` an independent copy of `a`. Changing one never changes the other.

> **Coming from C#:** A C++ `class` behaves like a C# `struct`: assigning it, or passing it to a function, copies the whole object. In C#, `var b = a;` with a class gives you two names for one object. In C++ you ask for a second name with `&`. The C++ keywords `class` and `struct` differ only in what is public by default.

A **reference**, written `Settings& same = a;`, is another name for an object that exists already. It is never empty, and it can't be pointed at another object later. So a function can take its parameter in three ways:

| You write | The function gets | Use it for |
|---|---|---|
| `Settings s` | its own copy | small things, or when it needs its own |
| `Settings& s` | your object, and may change it | "fill this in for me" |
| `const Settings& s` | your object, and may only read it | large things, such as strings |

## See it in C++

`demos/copies.cpp`:

```cpp
// What "=" does to an object in C++, and what one "&" changes.
#include <iostream>
#include <string>

struct Settings {
  std::string path;
  int samples;
};

void change_a_copy(Settings s) { s.samples = 100; }
void change_the_original(Settings& s) { s.samples = 100; }

int main() {
  Settings a{"/tmp/log.csv", 5};
  Settings b = a;  // a second, independent object
  b.samples = 9;
  std::cout << "a has " << a.samples << ", b has " << b.samples << "\n";

  Settings& same = a;  // not an object: a second name for a
  same.samples = 7;
  std::cout << "after changing 'same':     a has " << a.samples << "\n";

  change_a_copy(a);
  std::cout << "after change_a_copy:       a has " << a.samples << "\n";
  change_the_original(a);
  std::cout << "after change_the_original: a has " << a.samples << "\n";
  return 0;
}
```

```text
pi@sentinel:~/course/code $ ./build/m02/copies
a has 5, b has 9
after changing 'same':     a has 7
after change_a_copy:       a has 7
after change_the_original: a has 100
```

`change_a_copy` worked on its own copy and threw it away. The two functions differ by one `&`.

For a string or a number, copying is exactly what you want. The trouble starts when the object holds a number that *stands for* something.

## A cloakroom ticket

You hand in your coat and get ticket 3. You may write "3" on a second piece of paper, but that doesn't make a second coat. If somebody collects the coat with one ticket, the other is worthless. Later the cloakroom gives number 3 to a stranger, and now your old paper points at the stranger's coat.

A descriptor is that ticket. C++ copies the number as often as you like. The kernel knows nothing about your copies. `demos/stale_number.cpp` makes one:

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

`/dev/null` you know. `/dev/zero` is its counterpart for reading: it never ends, and every byte that you read from it has the value 0.

Before you run it, follow the numbers yourself. The kernel always gives out the lowest free number. What will `log` be?

## Run it

```text
pi@sentinel:~/course/code $ ./build/m02/stale_number
sensor: 3
copy  : 3
close(sensor): 0
read(copy): -1 (Bad file descriptor)
log   : 3
close(copy): 0
write(log): -1 (Bad file descriptor)
```

Read it as a story:

1. `sensor` and `copy` are both 3. There is one open file and two pieces of paper.
2. We close through `sensor`. Reading through `copy` fails. That is annoying, but honest.
3. We open the log. Number 3 is free, so the log gets it.
4. Somebody tidies up and closes `copy`. That **succeeds**, and it closes the log.
5. Writing to the log fails, in a part of the program that did nothing wrong.

Step 4 is the dangerous one, because no call reported an error there. In module 07 descriptors will stand for network conversations, and the same mistake would cut off the wrong one.

> **Common mistake:** Closing twice "to be safe". The second `close` is harmless only as long as nothing has been opened in between. In a program that runs for months, something will have been.

The cause is not `close`. Nothing in the program says who is responsible for number 3. We call that responsibility **ownership**: the owner is the one part of the program that must close it, exactly once.

> **On the bench:** Run `ls -l /proc/self/fd`. It lists the open descriptors of the `ls` program itself, with the file behind each number. `/proc/self` is a folder in which the kernel describes whichever process is asking. No wiring yet; the breadboard comes out in module 03.

## Check yourself

1. `Settings c = a; c.path = "x";`. What is `a.path` afterwards? And in C#, if `Settings` were a class?

<details><summary>Answer</summary>In C++ it is unchanged: <code>c</code> is a separate object with its own string. In C#, <code>c</code> and <code>a</code> would name the same object, so <code>a.path</code> would be "x".</details>

2. An object of `struct Log { int fd; };` is copied. How many open files are there now?

<details><summary>Answer</summary>Still one. The copy duplicates the number, and the kernel is not told. Now two objects both look responsible for the same file.</details>

3. In the demo, imagine that no log had been opened. What would `close(copy)` have returned?

<details><summary>Answer</summary>-1, with "Bad file descriptor". Number 3 was closed already, and nobody had received it again. The demo's <code>close</code> succeeded only because the log had number 3 by then.</details>

## Recap

- A C++ variable is the object. `=` copies it, and `&` gives an existing object another name.
- Copying a descriptor copies a number, not the open file.
- Without a clear owner, a descriptor is closed too early, too late or twice.

So who should be the owner? Something that is certain to do its work at the right moment. C++ has a moment that never gets missed, and it is the next lesson.
