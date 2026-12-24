# Written is not saved: fsync and rename

**Where we are.** Since module 01 you have treated a successful `write` as "it is in the file". For every other program on the Pi that is true. For a power cut it is not. This lesson shows where your bytes are after `write` returns, and how to replace a file so that it is never half finished.

## The tray on the desk

You hand a letter to an office. The clerk says "thank you" and puts it into a tray. From now on everybody in the office can look the letter up. Twice an hour somebody carries the tray to the archive. If the building burns down in between, the letter is gone, although the clerk did say thank you.

The tray is the **page cache**: memory of the kernel, in which it keeps the contents of files. `write` copies your bytes into it and returns. The kernel carries them to the card later, up to about half a minute later.

```text
 your program     kernel memory          microSD card
 +---------+      +------------+         +-----------+
 | "21.5"  | ---> | page cache | ------> |   file    |
 +---------+ write+------------+ later,  +-----------+
                    ^      or at fsync()
                    |
              every read() is
              answered from here
```

Now it matters *what* goes wrong:

| What happens | Your memory | Page cache | Card |
|---|---|---|---|
| the program crashes, or `kill -9` | lost | **stays** | stays |
| power cut | lost | **lost** | stays, perhaps with half a write |

> **Key term — fsync:** a system call that sends everything the kernel holds for one file to the card, and returns only when the card reports that it is done. `int fsync(int fd)`; -1 and `errno` for an error.

Why does the kernel not do that at once every time? Because a card is slow and wears out. Ten changes to the same page in the tray become one write to the card. That is good for you, as long as you say when it matters.

## Two dangers when you change a settings file

The obvious way to change a file is to open it with `O_TRUNC`, which empties it, and to write the new text. For a moment the old settings are gone and the new ones are not there yet. If the program dies in that moment, you have neither.

The cure is an old rule: **never edit, replace.**

1. Write the complete new text to a second file in the same directory, `settings.tmp`.
2. `fsync` it. Now the contents are on the card.
3. `rename("settings.tmp", "settings")`. The name moves from the old file to the new one.
4. `fsync` the directory. Now the *name* is on the card.

> **Key term — atomic:** happens completely or not at all, with no moment in between that anybody can see. `rename` is atomic. Whoever opens `settings` gets the complete old file or the complete new one.

Step 2 has to come before step 3. Otherwise the new name could reach the card before the new contents, and after a power cut `settings` would be the name of an empty file. (The file system on your Pi, ext4, often notices this pattern and helps out. Do not build on a favour.)

Step 4 surprises most people. A file does not contain its own name. The name is an entry in the directory, and the directory is a file of its own, with its own pages in the tray. You open it like a file, with `O_DIRECTORY`, and call `fsync` on it.

The two files must be in the same directory because `rename` only works inside one file system. `/tmp` is a different one.

## See it in C++

`demos/save_settings.cpp` has both ways, and a judge. Every version of the file has 400 lines that all carry the same number, so half a file or a mixture is easy to recognise:

```cpp
// Two ways to save a settings file, and a judge that says what is left of it.
//   save_settings edit FILE        empty the file and write it again, as fast as possible, for ever
//   save_settings replace FILE     write a temporary file, fsync, rename, for ever
//   save_settings once-edit FILE | once-replace FILE       the same, one time
//   save_settings check FILE       complete, damaged, empty or missing?
#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>

#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

constexpr int kLines = 400;

// All lines of one version carry the same number, so the judge can recognise a mixture.
std::string settings(int version) {
  std::string text;
  for (int i = 0; i < kLines; ++i) {
    text += "limit_" + std::to_string(i) + " = " + std::to_string(version) + "\n";
  }
  return text;
}

void write_all(int fd, std::string_view data) {
  while (!data.empty()) {
    // A small portion at a time, as a program does that writes line by line.
    const ssize_t n = ::write(fd, data.data(), std::min<std::size_t>(data.size(), 512));
    if (n < 0) {
      if (errno == EINTR) continue;
      nk::throw_errno("write");
    }
    data.remove_prefix(static_cast<std::size_t>(n));
  }
}

// What most programs do. O_TRUNC empties the file first.
void edit(const std::string& path, const std::string& text) {
  const nk::UniqueFd fd(::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644));
  if (!fd) nk::throw_errno("open " + path);
  write_all(fd.get(), text);
}

void fsync_directory(const std::string& directory) {
  const nk::UniqueFd fd(::open(directory.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
  if (!fd) nk::throw_errno("open directory " + directory);
  if (::fsync(fd.get()) < 0) nk::throw_errno("fsync directory " + directory);
}

void replace(const std::string& path, const std::string& text) {
  const std::string temporary = path + ".tmp";
  {
    const nk::UniqueFd fd(::open(temporary.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644));
    if (!fd) nk::throw_errno("open " + temporary);
    write_all(fd.get(), text);                                          // 1. a new file next to it
    if (::fsync(fd.get()) < 0) nk::throw_errno("fsync " + temporary);   // 2. contents on the card
  }
  if (::rename(temporary.c_str(), path.c_str()) < 0) nk::throw_errno("rename");   // 3. swap the name
  const auto parent = std::filesystem::path(path).parent_path();
  fsync_directory(parent.empty() ? "." : parent.string());              // 4. the name on the card
}

std::string judge(const std::string& path) {
  std::ifstream file(path);
  if (!file) return "missing";
  int lines = 0;
  std::string first, version;
  for (std::string line; std::getline(file, line); ++lines) {
    version = line.substr(line.find('=') + 1);
    if (lines == 0) first = version;
    if (version != first) return "damaged";
  }
  if (lines == 0) return "empty";
  return lines == kLines ? "complete" : "damaged";
}

int main(int argc, char** argv) {
  const std::string how = argc == 3 ? argv[1] : "";
  try {
    if (how == "check") {
      std::cout << judge(argv[2]) << "\n";
    } else if (how == "once-edit") {
      edit(argv[2], settings(1));
    } else if (how == "once-replace") {
      replace(argv[2], settings(1));
    } else if (how == "edit" || how == "replace") {
      for (int version = 1;; ++version) {
        how == "edit" ? edit(argv[2], settings(version)) : replace(argv[2], settings(version));
      }
    } else {
      std::cerr << "usage: save_settings edit|replace|once-edit|once-replace|check FILE\n";
      return 2;
    }
  } catch (const std::exception& problem) {
    std::cerr << "save_settings: " << problem.what() << "\n";
    return 1;
  }
}
```

- `replace` closes the new file before the `rename`, at the end of the inner `{ }`. `UniqueFd` does it. That is tidy, not essential: the rename works with an open file as well.
- Every call is checked. A `write` that worked says nothing about the card. A dying card often shows itself as an error from `fsync`, and that is your only chance to hear about it.
- `text` is written in portions of 512 bytes, as if line by line. That makes the dangerous moment longer, but it does not invent it.

## Run it: 200 crashes

`timeout -s KILL 0.05` starts a program and kills it after 50 milliseconds, wherever it happens to be. We do that 200 times and let the judge look after each crash. `sort | uniq -c` counts equal lines:

```text
pi@sentinel:~/course/code $ cd build/m20
pi@sentinel:~/course/code/build/m20 $ for i in $(seq 200); do
>   timeout -s KILL 0.05 ./save_settings edit /tmp/s.conf
>   ./save_settings check /tmp/s.conf
> done 2>/dev/null | sort | uniq -c
     65 complete
      1 damaged
    134 empty
```

Then the same with `replace` in place of `edit`:

```text
    200 complete
```

These are real numbers from a PC. Yours will differ for `edit`. For `replace` there is only one acceptable result.

"Empty" is the most common damage. Emptying a file is quick, and then the program is busy writing. This is why so many devices come back from a power cut with *no* settings rather than with wrong ones.

> **Pi 4B limit:** The loop runs in `/tmp`, which is in memory on Raspberry Pi OS. On the card, `replace` would wait for the card at every `fsync`, and a test like this would write a few thousand times for nothing. Try dangerous things in `/tmp`.

## A power cut in a box

A `kill` leaves the page cache alone, so that test says nothing about `fsync`. You could pull the plug, but there is a kinder way. We make a file that plays the part of an SD card. The kernel treats it as a disk (`-o loop`). Copying that file is like photographing the card: the copy holds what has reached the "card" so far, and nothing from the tray.

```text
$ cd /tmp
$ truncate -s 64M card.img
$ /usr/sbin/mkfs.ext4 -q card.img
$ mkdir -p card
$ sudo mount -o loop card.img card
$ sudo chown pi card
$ ~/course/code/build/m20/save_settings once-edit card/edited.conf
$ ~/course/code/build/m20/save_settings once-replace card/replaced.conf
$ cp card.img after.img
$ ls -l card
-rw-r--r-- 1 pi pi  5490 Dec 24 12:42 edited.conf
drwx------ 2 root root 16384 Dec 24 12:42 lost+found
-rw-r--r-- 1 pi pi  5490 Dec 24 12:42 replaced.conf
```

Do the three commands before `ls` without a long pause, or the kernel has time to empty the tray. Both files look perfect. Now "restart" with the photograph:

```text
$ sudo umount card
$ sudo mount -o loop after.img card
$ ls -l card
-rw-r--r-- 1 pi pi     0 Dec 24 12:42 edited.conf
drwx------ 2 root root 16384 Dec 24 12:42 lost+found
-rw-r--r-- 1 pi pi  5490 Dec 24 12:42 replaced.conf
$ sudo umount card
```

The program reported success for both files. One of them has 5,490 bytes, the other has none. (This run is from a PC; only the owner's name is changed.)

> **Safety:** `mkfs.ext4` erases what it is given. Here that is a file in `/tmp`. Never type a name that begins with `/dev/` there.

## Check yourself

1. A program writes a file without `fsync` and crashes one second later. The Pi keeps running. Is the text lost?

<details><summary>Answer</summary>No. The bytes are in the page cache, which belongs to the kernel and not to the program. The kernel will write them to the card. Only a power cut or a crash of the whole system in that time would lose them.</details>

2. Somebody writes `settings.tmp` in `/tmp` and renames it to `/home/pi/settings`. What happens?

<details><summary>Answer</summary><code>rename</code> fails with <code>EXDEV</code> ("Invalid cross-device link"), because <code>/tmp</code> is another file system. Put the temporary file next to the real one.</details>

3. After a crash, a file `settings.tmp` is left over. Is that a problem?

<details><summary>Answer</summary>No. The rename did not happen, so <code>settings</code> is still the complete old file. The next <code>replace</code> opens the leftover with <code>O_TRUNC</code> and starts afresh.</details>

## Recap

- `write` reaches the kernel's memory, and that survives a crash of your program. `fsync` reaches the card, and only that survives a power cut.
- Never edit a file that matters: new file, `fsync`, `rename`, `fsync` the directory.
- A successful `write` is not proof. Check `fsync` as well.

Replacing a whole file is fine for settings that change once a month. A reading arrives every few seconds. For that we need a file that grows, and a way to survive a torn end.
