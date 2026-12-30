# A class that can be handed over

**Where we are.** In lesson 4 you handed over a `unique_ptr`, and saw that moving an `int` only copies it. The guard for descriptors holds an `int`. So nobody can write its move for us, and we have to say ourselves what "hand over" means. We practise on an owner of another kind: an object that owns a file **on disk** and deletes it at the end.

## Two situations, two functions

A handover can meet two situations, and there is one function for each:

```cpp
ScratchFile b = std::move(a);  // b is new:       move construction
b = std::move(c);              // b exists:       move assignment
```

In the class they look like this:

```cpp
ScratchFile(ScratchFile&& other) noexcept;             // move construction
ScratchFile& operator=(ScratchFile&& other) noexcept;  // move assignment
```

`&&` is a reference that only accepts an object whose content may be taken: one without a name, or one marked with `std::move`.

`noexcept` promises that the function never throws. A handover only passes things on, so it can keep that promise. If it threw all the same, the program would be ended. `std::vector` looks for this word when it needs a larger block. If the elements could also be copied, it moves them only if the move is `noexcept`.

## The empty state comes first

After the move, the source must own nothing, and its destructor must do no harm. So before you write any move, decide how your class says "I own nothing". For the file it is an empty path. For a descriptor it is -1. Every function of the class then respects this state.

With that, the two functions have these jobs:

| | Move construction | Move assignment |
|---|---|---|
| 1. | – | is it me? Then do nothing |
| 2. | – | finish with what I own now |
| 3. | take what `other` owns | take what `other` owns |
| 4. | leave `other` empty | leave `other` empty |

Assignment has more to do, because this object already lives and may own something. If it forgets step 2, the old file is never deleted, and nobody is told.

Step 1 is about an object moved into itself. It sounds silly, but with two names for one object it happens. Without the check, step 2 would delete the very file that we want to keep.

Follow `b = std::move(c)` for two files. Only the path moves from object to object. The file on the disk stays where it is. After step 2 the old path still stands in `b`, although its file is gone; step 3 overwrites it. At the end `c` owns nothing and deletes nothing, and `b` deletes file 2.

```visual
file: move-assignment.html
caption: The four jobs of the table, and then the end of both objects. Switch to "Step 2 forgotten" and look at the disk.
text: On the left is what the objects b and c hold, a path each, and which job is running. On the right is what is on the disk. At first b has the path /tmp/m02-scratch-1, c has the path /tmp/m02-scratch-2, and both files exist. You choose whether all four steps are done or step 2 is forgotten. There are six steps.
  First version, all four steps done:
  Step 1, is it me? b and c are two different objects, so the work goes on.
  Step 2, finish with mine: file 1 is deleted from the disk. The path in b is now out of date.
  Step 3, take the path: b now has the path of file 2. The file itself has not moved. What is left in c is shown as a question mark, because nobody promises what it is.
  Step 4, empty the source: the path of c is empty for certain.
  Step 5, c ends: its path is empty, so nothing is deleted.
  Step 6, b ends: file 2 is deleted. Two files, two deletions, and nothing is left behind.
  Second version, step 2 forgotten:
  Step 2: nothing is deleted, and nobody is told. Both files are still on the disk.
  Step 3: the path of file 2 replaces the path of file 1 in b. Now no object knows file 1 any more, and it is marked "no owner".
  Steps 4 and 5: as before.
  Step 6: b deletes file 2. File 1 stays on the disk.
  From step 3 on, the objects on the left look the same in both versions. Only the disk shows the mistake.
  The picture is a simulation.
```

## See it in C++

`demos/scratch_file.cpp`:

```cpp
// A class that can be handed over: it owns one file on disk and deletes it at the end.
//   scratch_file [FOLDER]     makes its files in FOLDER, or in /tmp
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#include <cstring>
#include <iostream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

class ScratchFile {
 public:
  explicit ScratchFile(const std::string& path) : path_(path) {
    // O_EXCL: fail if the file exists already. We only delete what we have created.
    const int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (fd < 0) {
      const int error = errno;
      throw std::system_error(error, std::generic_category(), "create " + path);
    }
    close(fd);
  }
  ~ScratchFile() { remove(); }

  ScratchFile(const ScratchFile&) = delete;             // no: ScratchFile b = a;
  ScratchFile& operator=(const ScratchFile&) = delete;  // no: b = a;

  // Move construction: take the path, and leave the source owning nothing.
  ScratchFile(ScratchFile&& other) noexcept : path_(std::move(other.path_)) {
    other.path_.clear();
  }
  // Move assignment: this object may own a file already, so finish with that one first.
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
    if (unlink(path_.c_str()) == 0) {  // the system call that deletes a file
      std::cout << "  deleted " << path_ << "\n";
    } else {
      const int error = errno;  // a destructor calls us: report the failure, do not throw
      std::cerr << "  NOT deleted: " << path_ << ": " << std::strerror(error) << "\n";
    }
  }

  std::string path_;
};

ScratchFile make_scratch(const std::string& folder, int number) {
  ScratchFile file(folder + "/m02-scratch-" + std::to_string(number));
  return file;  // ownership leaves with the return value
}

int main(int argc, char** argv) {
  const std::string folder = argc > 1 ? argv[1] : "/tmp";
  try {
    ScratchFile a = make_scratch(folder, 1);
    std::cout << "a owns '" << a.path() << "'\n";

    // ScratchFile b = a;          // does not compile: copying is deleted
    ScratchFile b = std::move(a);  // compiles: we said that a gives it up
    std::cout << "a owns '" << a.path() << "', b owns '" << b.path() << "'\n";

    std::cout << "assigning file 2 to b:\n";
    b = make_scratch(folder, 2);

    std::vector<ScratchFile> files;
    files.push_back(std::move(b));
    files.push_back(make_scratch(folder, 3));
    std::cout << "end of the block:\n";
  } catch (const std::system_error& e) {
    std::cerr << "scratch_file: " << e.what() << "\n";
    return 1;
  }
  return 0;
}
```

- `O_EXCL` in the constructor is ownership thinking again. Without it, `open` would accept a file that somebody else has put there, and our destructor would delete it.
- `remove()` checks for the empty state, so a moved-from object ends without harm. All deleting goes through this one function. It says `deleted` only after `unlink` has succeeded. If `unlink` fails, it prints the reason and doesn't throw, because the destructor calls it.
- `other.path_.clear()` looks unnecessary, because a moved-from string is *often* empty. But "often" is not a promise (lesson 4), so we make sure.
- `this` is the address of the current object, and `&other` is the address of the other one. If they are equal, there is only one object.
- `return *this;` returns the object itself, as every assignment operator does.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m02/scratch_file
a owns '/tmp/m02-scratch-1'
a owns '', b owns '/tmp/m02-scratch-1'
assigning file 2 to b:
  deleted /tmp/m02-scratch-1
end of the block:
  deleted /tmp/m02-scratch-2
  deleted /tmp/m02-scratch-3
```

Count the deletions: three files, three lines, each printed after `unlink` reported success. That is all, although the program had more `ScratchFile` objects than that. The hollow ones ended silently. File 1 went at the assignment, because `b` had to finish with it before taking file 2.

If you see `create /tmp/m02-scratch-1: File exists`, that name is taken. The program has stopped and has not touched the file. **Don't delete it to get on.** It may be left from a run that was broken off, or it may belong to something else, and the message can't tell you which. Give the demo a folder of its own instead:

```text
pi@sentinel:~/course/code $ mkdir -p ~/bench/scratch
pi@sentinel:~/course/code $ ./build/m02/scratch_file ~/bench/scratch
```

Now ask for a copy. Make your own version, as in module 01:

```text
pi@sentinel:~/course/code $ mkdir -p ~/bench
pi@sentinel:~/course/code $ cp m02-systems-cpp/demos/scratch_file.cpp ~/bench
pi@sentinel:~/course/code $ nano ~/bench/scratch_file.cpp
```

Remove the `//` in front of `ScratchFile b = a;` and delete the line below it. Compile:

```text
$ g++ -std=c++20 ~/bench/scratch_file.cpp -o ~/bench/scratch_file
…scratch_file.cpp:70:21: error: use of deleted function
  'ScratchFile::ScratchFile(const ScratchFile&)'
   70 |     ScratchFile b = a;
      |                     ^
```

You will meet this message often. It means: you wrote a copy where only a handover is allowed.

## The other order, for numbers

`ScratchFile` finishes with the old thing and then stores the new one. You can turn that round: store the new value first, keep the old one in a local variable, and then decide whether it must be released. `std::exchange` does the first two in one step:

```cpp
const int old = std::exchange(fd_, new_fd);
// now look at old and new_fd, and decide
```

This order suits descriptors. A number can be compared: is `old` a real descriptor, and is it perhaps the *same* as the new one? You will need exactly these questions in the lab.

> **Common mistake:** Writing special functions for every class. You need them only in the few classes that own a raw resource directly. A class whose members are strings, vectors, `unique_ptr`s or `ScratchFile`s needs none: the compiler moves and destroys each member correctly. Let one class own one thing, and build the rest from those.

> **On the bench:** The program has told you what `unlink` answered. Now ask the disk: run `ls /tmp/m02-scratch*` after the program. `ls` complains that there is no such file, and that is the result you want.

> **Pi 4B limit:** `/tmp` is kept in memory on this system, so these files cost the microSD card nothing. For files that you create and delete all the time, that is the right place: every write to the card wears it a little.

## Check yourself

1. A class has the member `int fd_` and a destructor that closes it. Somebody writes its move constructor as `: fd_(std::move(other.fd_)) {}`. What goes wrong?

<details><summary>Answer</summary>Moving an int copies it. Both objects now hold the number, so the file is closed twice. The source has to be set to -1.</details>

2. Which step of move assignment would you miss without noticing, because the program still prints the right results?

<details><summary>Answer</summary>Step 2, finishing with what the target already owns. Nothing crashes. One file stays on the disk, or one descriptor stays open, for every assignment.</details>

3. `struct Pair { ScratchFile one; ScratchFile two; };`. Can a `Pair` be copied? Can it be moved?

<details><summary>Answer</summary>It can't be copied, because its members can't. It can be moved, and you write nothing for it: the compiler moves both members.</details>

## Recap

- Decide on the empty state first. Then every function respects it.
- Move construction takes and empties. Move assignment first finishes with what the target owns, and survives being moved into itself.
- Only a class that owns a raw resource needs these functions.

You can now give things away safely. Most functions, though, don't want to own anything. They only want to look at your data for a moment.
