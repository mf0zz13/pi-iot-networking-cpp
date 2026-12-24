# One owner at a time: deleted copies, moves and unique_ptr

**Where we are.** In lesson 2, `FdGuard` closed its descriptor on every way out. But it could not leave its block. A function that opens a file for you must be able to hand it over. This lesson is about handing over, and about preventing the copy that would ruin it.

## Why copying must go

If you say nothing, the compiler writes a copy operation for your class. It copies each member. For `FdGuard` that means copying the number:

```text
FdGuard a(3);        a: [3]
FdGuard b = a;       a: [3]   b: [3]     one open file
}                    ~b closes 3, then ~a closes 3 again
```

That is the stale number from lesson 1, produced automatically. A *correct* copy does not help us either: two objects cannot both be the only one responsible. So we forbid it:

```cpp
FdGuard(const FdGuard&) = delete;             // no: FdGuard b = a;
FdGuard& operator=(const FdGuard&) = delete;  // no: b = a;
```

The first line is the copy constructor: it makes a new object from an old one. The second is copy assignment: it overwrites an object that exists already. `= delete` turns any use of them into a compiler error. A bug that needed months to show itself now stops the build.

## Moving: the ticket changes hands

Handing over is different from copying. Think of the cloakroom ticket again: I give you *my* ticket, and my pocket is empty afterwards. One coat, one ticket, a new holder.

> **Key term — move:** an operation that takes what one object owns and puts it into another. The source is left without it.

A class says how to be moved with two more functions. Their parameter has two ampersands:

```cpp
ScratchFile(ScratchFile&& other) noexcept;             // move construction
ScratchFile& operator=(ScratchFile&& other) noexcept;  // move assignment
```

`&&` is a reference that only accepts an object whose content may be taken. Two kinds of expression qualify: an object without a name that is about to disappear, such as a function's result, and an object you have marked with `std::move`.

> **Key term — std::move:** moves nothing. It is a cast that says "you may take the content of this one". The taking happens in the move constructor or move assignment that receives it.

`noexcept` promises that the function never throws. Moving should only hand things over, so it can keep that promise. `std::vector` looks for it when it needs a larger block: elements that can be copied are moved only if their move makes this promise.

## What "moved-from" means

After a move, the source object still exists. Its destructor will still run. So the move must leave it in a state in which the destructor does no harm. What that state is depends on the type:

| Type | The source after a move |
|---|---|
| `std::unique_ptr` | guaranteed empty |
| `std::string`, `std::vector` | valid, but the content is not specified; often empty |
| `int` | **unchanged**: an int has nothing to hand over, so it is copied |
| your own class | whatever your move functions leave behind |

Two things are always allowed with a moved-from object: destroy it, or give it a new value. Do not read it unless the type promises what you will find.

> **Coming from C#:** C# has no such state. Its assignment passes a reference around, and the object stays whole. In C++ the compiler does **not** stop you from using a moved-from variable. It compiles, and you get a hollow object. After writing `std::move(x)`, treat `x` as empty.

The `int` line in that table deserves a second look, because a descriptor *is* an int. Moving it leaves the old number in place. You must overwrite it yourself. The standard library has a helper: `std::exchange(x, value)`, from `<utility>`, stores `value` in `x` and returns what was there before. `demos/moved_from.cpp` shows all four cases:

```cpp
// What is left behind after a move? It depends on the type.
#include <iostream>
#include <memory>
#include <string>
#include <utility>

int main() {
  std::string text = "a log line that is too long to fit inside the string object";
  const std::string copied = text;            // copy: two sets of characters
  const std::string moved = std::move(text);  // move: the characters change owner
  std::cout << "copied has " << copied.size() << " characters, moved has " << moved.size() << "\n";
  text = "new content";  // a moved-from object may be given a new value
  std::cout << "text is usable again: " << text << "\n";

  std::unique_ptr<int> first = std::make_unique<int>(48200);  // an int on the heap, one owner
  std::unique_ptr<int> second = std::move(first);
  std::cout << "first is " << (first ? "full" : "empty") << ", second holds " << *second << "\n";

  int fd = 3;
  const int taken = std::move(fd);  // an int has nothing to hand over, so it is copied
  std::cout << "fd is still " << fd << ", taken is " << taken << "\n";
  const int exchanged = std::exchange(fd, -1);  // returns the old value, stores the new one
  std::cout << "fd is now " << fd << ", exchanged is " << exchanged << "\n";
  return 0;
}
```

`std::unique_ptr<int>`, from `<memory>`, is the standard library's own single owner, for one object on the heap. `std::make_unique<int>(48200)` creates the object. `*second` reaches it, `if (first)` asks whether there is one, and the destructor frees it. It cannot be copied, only moved. In modern C++ you hardly ever write `new` or `delete` yourself.

When would you want one object on the heap? When it may or may not exist, when it must outlive the function that creates it, or when its exact type is only known at run time. Module 03 uses that last case.

## See it in C++

Now a class of our own. `demos/scratch_file.cpp` owns a temporary file on disk and deletes it when its life ends. `unlink` is the system call that deletes a file by name.

```cpp
// A move-only class: it owns one file on disk and deletes it when its life ends.
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#include <iostream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

class ScratchFile {
 public:
  explicit ScratchFile(std::string path) : path_(std::move(path)) {
    const int fd = open(path_.c_str(), O_WRONLY | O_CREAT, 0644);
    if (fd < 0) throw std::system_error(errno, std::generic_category(), "create " + path_);
    close(fd);
  }
  ~ScratchFile() { remove(); }

  ScratchFile(const ScratchFile&) = delete;             // no copy construction
  ScratchFile& operator=(const ScratchFile&) = delete;  // no copy assignment

  // Move construction: take the path, and leave the source owning nothing.
  ScratchFile(ScratchFile&& other) noexcept : path_(std::move(other.path_)) {
    other.path_.clear();
  }
  // Move assignment: this object may already own a file, so finish with that one first.
  ScratchFile& operator=(ScratchFile&& other) noexcept {
    if (this != &other) {
      remove();
      path_ = std::move(other.path_);
      other.path_.clear();
    }
    return *this;
  }

  const std::string& path() const { return path_; }

 private:
  void remove() noexcept {
    if (path_.empty()) return;  // empty means "I own nothing"
    std::cout << "  deleting " << path_ << "\n";
    unlink(path_.c_str());  // the system call that deletes a file
  }

  std::string path_;
};

ScratchFile make_scratch(int number) {
  ScratchFile file("/tmp/scratch-" + std::to_string(number));
  return file;  // ownership leaves with the return value
}

int main() {
  ScratchFile a = make_scratch(1);
  std::cout << "a owns " << a.path() << "\n";

  // ScratchFile b = a;          // does not compile: copying is deleted
  ScratchFile b = std::move(a);  // compiles: we said that a gives it up
  std::cout << "a owns '" << a.path() << "', b owns '" << b.path() << "'\n";

  std::cout << "assigning file 2 to b:\n";
  b = make_scratch(2);

  std::vector<ScratchFile> files;
  files.push_back(std::move(b));
  files.push_back(make_scratch(3));
  std::cout << "end of main:\n";
  return 0;
}
```

- The constructor takes its string by value and moves it into the member. The caller's text is copied at most once, and `path` is a local that nobody needs afterwards.
- An empty path means "I own nothing". Every movable owner needs such an empty state. `remove()` checks it, so a moved-from object is destroyed without harm.
- The move constructor takes the string, then calls `other.path_.clear()`. A moved-from string is *often* empty, but "often" is not a promise, so we make sure.
- Move assignment has more to do. This object may already own a file. It must finish with that one first, or the file is never deleted.
- `if (this != &other)` handles an object moved into itself. `this` is the address of the current object. Without the check, `remove()` would delete the file we are trying to keep.
- `return *this;` returns the object itself, as every assignment operator does.
- There are two ways to replace what an object owns. This class finishes with the old thing and then stores the new one. With `std::exchange` you can turn that round: store the new value, keep the old one in a local variable, then look at both and decide whether the old one must be released. The second order suits numbers such as descriptors, because the two may turn out to be equal.
- In `make_scratch` there is no `std::move` at `return file;`. The compiler knows that a returned local is about to disappear, and hands it over by itself.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m02/moved_from
copied has 59 characters, moved has 59
text is usable again: new content
first is empty, second holds 48200
fd is still 3, taken is 3
fd is now -1, exchanged is 3
pi@sentinel:~/course/code $ ./build/m02/scratch_file
a owns /tmp/scratch-1
a owns '', b owns '/tmp/scratch-1'
assigning file 2 to b:
  deleting /tmp/scratch-1
end of main:
  deleting /tmp/scratch-2
  deleting /tmp/scratch-3
```

Count the deletions: three files, three lines, although the program had many more `ScratchFile` objects than that. The hollow ones ended silently.

Now remove the comment marks in front of `ScratchFile b = a;` and take the `std::move` line out. Rebuild. The important part of the message is:

```text
error: use of deleted function 'ScratchFile::ScratchFile(const ScratchFile&)'
```

You will see it often in this course. It means: you wrote a copy where only a handover is allowed. Put the line back afterwards.

> **Common mistake:** Writing five special functions for every class. You need them only in the few classes that own a raw resource directly. A class whose members are strings, vectors, `unique_ptr`s or `ScratchFile`s needs none: the compiler destroys and moves each member correctly. Own one thing per class, and build the rest from those.

> **On the bench:** No parts today. On the Pi, run `ls /tmp/scratch*` after the program. `ls` complains that there is no such file, and that is the result you want.

## Check yourself

1. After `b = std::move(a);`, does `a`'s destructor still run?

<details><summary>Answer</summary>Yes, at the end of its block, as always. Moving empties an object but does not end its life. That is why the empty state must be harmless.</details>

2. A class has one member, `int fd_`, and a destructor that closes it. Somebody writes the move constructor as `: fd_(std::move(other.fd_)) {}`. What goes wrong?

<details><summary>Answer</summary>Moving an int copies it. Both objects now hold the number, so it is closed twice. The source must be set to a value that means "nothing".</details>

3. Why must move assignment do more than move construction?

<details><summary>Answer</summary>A new object owns nothing yet. An object that is assigned to may already own something, and has to release that first.</details>

## Recap

- An owner of a raw resource deletes its copy operations, so that there is exactly one owner.
- A move hands ownership over and must leave the source in a harmless empty state. For an int, you have to do that yourself.
- `std::unique_ptr` is the ready-made single owner for an object on the heap.

Most functions, though, do not want to own anything. They only want to look at your data for a moment. The next lesson is about lending.
