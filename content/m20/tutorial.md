# Tutorial: blackbox, a recorder that you may kill

You are going to build `blackbox`. It records the temperature in a file on the card, writes rarely, and shows with one LED whether everything is safe. Then you kill it, tear its file and fill up its disk, and it gets over all of it.

The file is a text file this time, with one checksum per line. That way you can read it with `cat`, and you see that the ideas of lessons 3 to 5 do not depend on one format. The lab uses binary records and does more with them.

You need the breadboard from modules 03 and 05, two SSH windows and about 45 minutes. No `sudo` until step 6.

**Without the breadboard:** put `NK_SIM=1` in front of the command. The button is out of reach then; everything else works.

## Step 1: A line that can prove itself

**Goal:** two functions. `seal` adds a checksum to a text, `unseal` checks it.

Create `~/bench/blackbox.cpp`:

```cpp
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

#include "nk/bytes.hpp"

std::uint32_t crc32(nk::ByteView data) {
  std::uint32_t crc = 0xFFFFFFFF;
  for (const std::uint8_t byte : data) {
    crc ^= byte;
    for (int bit = 0; bit < 8; ++bit) crc = (crc & 1) ? (crc >> 1) ^ 0xEDB88320 : crc >> 1;
  }
  return ~crc;
}

// "21.5" becomes "037bad9e 21.5\n": eight hex digits, a space, the text.
std::string seal(std::string_view text) {
  char checksum[16];
  std::snprintf(checksum, sizeof checksum, "%08x ", static_cast<unsigned>(crc32(nk::as_bytes(text))));
  return checksum + std::string(text) + "\n";
}

// The text of a line (without its \n), or nullopt if the line is not what seal() wrote.
std::optional<std::string> unseal(std::string_view line) {
  if (line.size() < 9) return std::nullopt;
  const std::string_view text = line.substr(9);
  if (seal(text) != std::string(line) + "\n") return std::nullopt;
  return std::string(text);
}

int main() {
  std::cout << seal("21.5");
  for (const std::string line : {"037bad9e 21.5", "037bad9e 21.6", "037bad9e 21", "hello"}) {
    std::cout << line << " -> " << unseal(line).value_or("(damaged)") << "\n";
  }
}
```

**Run it:**

```text
pi@sentinel:~/bench $ g++ -std=c++20 -Wall -Wextra -Wpedantic -g \
    -I ~/course/code/netkit/include blackbox.cpp -o blackbox
pi@sentinel:~/bench $ ./blackbox
037bad9e 21.5
037bad9e 21.5 -> 21.5
037bad9e 21.6 -> (damaged)
037bad9e 21 -> (damaged)
hello -> (damaged)
```

**Why.** `%08x` prints a number as eight hexadecimal digits, with zeros in front. So the checksum always has the same length, and the text begins at position 9.

`unseal` does not take the checksum apart. It seals the text again and compares the whole line. That is shorter, and it is also stricter: `037BAD9E 21.5` is refused, although the number is the same. A line is either exactly what `seal` writes, or it is damaged.

Where is the length from lesson 4? Here the newline marks the end of a record. That works, because our texts never contain a newline. Binary data could.

## Step 2: Collect, then write once

**Goal:** a reading every few seconds, and one write for many readings.

Replace the include lines by these:

```cpp
#include <fcntl.h>
#include <sys/epoll.h>
#include <unistd.h>

#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>

#include "nk/bench.hpp"
#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/event_loop.hpp"
#include "nk/signals.hpp"
#include "nk/timer.hpp"
#include "nk/unique_fd.hpp"

using namespace std::chrono_literals;
```

Put this class below `unseal`:

```cpp
class BlackBox {
 public:
  BlackBox(nk::Bench& bench, const std::string& path, int batch)
      : bench_(bench), path_(path), batch_(batch),
        fd_(::open(path.c_str(), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644)) {
    if (!fd_) nk::throw_errno("open " + path);
  }

  void measure() {
    const nk::Reading reading = bench_.temperature->read();
    waiting_ += seal(std::to_string(reading.unix_ms) + " " + std::to_string(reading.value));
    ++waiting_count_;
    if (waiting_count_ >= batch_) save();
  }

  void save() {
    if (waiting_.empty()) return;
    const ssize_t put = ::write(fd_.get(), waiting_.data(), waiting_.size());
    if (put != static_cast<ssize_t>(waiting_.size()) || ::fsync(fd_.get()) < 0) {
      std::perror("blackbox: write");
      return;
    }
    std::cout << "saved " << waiting_count_ << " readings" << std::endl;
    waiting_.clear();
    waiting_count_ = 0;
  }

 private:
  nk::Bench& bench_;
  std::string path_;
  int batch_;
  nk::UniqueFd fd_;
  std::string waiting_;       // sealed lines that exist only in memory
  int waiting_count_ = 0;
};
```

And replace `main`:

```cpp
int main(int argc, char** argv) {
  if (argc < 2 || argc > 4) {
    std::cerr << "usage: blackbox FILE [SECONDS_BETWEEN_READINGS [READINGS_PER_WRITE]]\n";
    return 2;
  }
  try {
    const std::chrono::seconds interval(argc > 2 ? std::stoi(argv[2]) : 2);
    const int batch = argc > 3 ? std::stoi(argv[3]) : 15;
    nk::SignalFd signals({SIGINT, SIGTERM});
    nk::Bench bench = nk::open_bench();
    BlackBox box(bench, argv[1], batch);

    nk::EventLoop loop;
    nk::TimerFd clock;
    clock.arm(interval, interval);
    loop.add(clock.fd(), EPOLLIN, [&](std::uint32_t) {
      clock.acknowledge();
      box.measure();
    });
    loop.add(signals.fd(), EPOLLIN, [&](std::uint32_t) {
      signals.read_signal();
      box.save();
      loop.stop();
    });
    loop.run();
  } catch (const std::exception& problem) {
    std::cerr << "blackbox: " << problem.what() << "\n";
    return 1;
  }
}
```

**Run it** with one reading per second and three readings per write. Press Ctrl-C after about five seconds:

```text
pi@sentinel:~/bench $ ./blackbox /tmp/box.log 1 3
saved 3 readings
saved 2 readings
pi@sentinel:~/bench $ cat /tmp/box.log
fc292125 1798136312009 21.000000
b2f54f34 1798136313009 21.209057
4ba5ad02 1798136314000 21.415823
e064c0f8 1798136315000 21.618034
8c0ffb29 1798136316000 21.813473
```

(On the Pi, "No TMP102 …" appears first if you have no sensor. The values here are from the simulation.)

**Why.** Look at how `save` treats the card. All lines that have collected go out with a single `write`, followed by a single `fsync`. Only when both have worked is `waiting_` cleared. If you cleared it first, an error would cost you all of them.

Ctrl-C arrives as an event in the loop (module 14). So the program gets the chance to save two more readings before it goes. A planned stop loses nothing.

## Step 3: One LED tells the truth

**Goal:** green means "I could lose power now, and nothing would be missing". The button writes at once.

Three states and three events, above the class:

```cpp
enum class Storage { Saved, Waiting, Failed };
enum class StorageEvent { Measured, WriteOk, WriteFailed };

Storage next(Storage state, StorageEvent event) {
  switch (event) {
    case StorageEvent::Measured: return state == Storage::Failed ? Storage::Failed : Storage::Waiting;
    case StorageEvent::WriteOk: return Storage::Saved;
    case StorageEvent::WriteFailed: return Storage::Failed;
  }
  return state;
}
```

Two private functions, right below `private:`:

```cpp
  void handle(StorageEvent event) {
    const Storage before = state_;
    state_ = next(state_, event);
    if (state_ != before) show();
  }

  void show() {
    bench_.green->set(state_ == Storage::Saved);
    bench_.yellow->set(state_ == Storage::Waiting);
    bench_.red->set(state_ == Storage::Failed);
  }
```

A new member at the end of the class: `Storage state_ = Storage::Saved;`. Then report the events:

- in `measure`, after `++waiting_count_;`: `handle(StorageEvent::Measured);`
- in `save`, replace the `return;` after `perror` by `return handle(StorageEvent::WriteFailed);`
- at the end of `save`: `handle(StorageEvent::WriteOk);`
- at the end of the constructor: `show();`

And the button, in `main`, after the timer:

```cpp
    loop.add(bench.button->fd(), EPOLLIN, [&](std::uint32_t) {
      while (const auto event = bench.button->read_event()) {
        if (event->pressed) box.save();
      }
    });
```

**Run it** with `./blackbox /tmp/box.log 2 15`.

> **On the bench:** Green for two seconds, then yellow for half a minute, then green for a moment. Press the button while yellow is on: green at once. You have just done by hand what a device does when it knows that it will be switched off.

**Why.** `next` starts its `switch` with the event, not with the state, because here nearly every event leads to the same state from everywhere. There is one exception, in `Measured`: after a failed write, a new reading does not make things better, so red stays red until a write succeeds. Without that rule, red would go out after two seconds, and nobody would see it.

## Step 4: Wake up after a crash

**Goal:** at the start, find out what is in the file and remove a torn end.

Add the function `recover` in the private part:

```cpp
  // Counts the good lines and cuts off everything behind the last one.
  void recover() {
    std::ifstream file(path_, std::ios::binary);
    const std::string data(std::istreambuf_iterator<char>(file), {});
    std::string_view rest = data;
    int lines = 0;
    std::string last = "none";
    while (true) {
      const auto newline = rest.find('\n');
      if (newline == std::string_view::npos) break;   // no newline: the writer did not finish
      const auto text = unseal(rest.substr(0, newline));
      if (!text) break;
      last = *text;
      ++lines;
      rest.remove_prefix(newline + 1);
    }
    good_size_ = static_cast<off_t>(data.size() - rest.size());
    std::cout << lines << " good lines, last: " << last << "\n";
    if (rest.empty()) return;
    std::cout << "cutting off " << rest.size() << " damaged bytes" << std::endl;
    if (::ftruncate(fd_.get(), good_size_) < 0) nk::throw_errno("ftruncate " + path_);
    if (::fsync(fd_.get()) < 0) nk::throw_errno("fsync " + path_);
  }
```

It needs a member, `off_t good_size_ = 0;`, below `fd_`. (`off_t` is the type for positions in a file.) Call `recover();` in the constructor, before `show();`.

`good_size_` helps `save`, too. Replace the two parts around the error:

```cpp
      std::perror("blackbox: write");
      // A part may have been written. Cut it off, so that the next try starts on a clean line.
      if (::ftruncate(fd_.get(), good_size_) < 0) std::perror("blackbox: ftruncate");
      return handle(StorageEvent::WriteFailed);
    }
    good_size_ += put;
    std::cout << "saved " << waiting_count_ << " readings, " << good_size_ << " bytes in the file" << std::endl;
```

**Run it** on the file you already have. Then damage the file: `>>` adds half a line at the end.

```text
pi@sentinel:~/bench $ printf '4f0a9c21 17981' >> /tmp/box.log
pi@sentinel:~/bench $ ./blackbox /tmp/box.log 1 5
17 good lines, last: 1798136009761 21.813473
cutting off 14 damaged bytes
saved 2 readings, 627 bytes in the file
```

Look at the end of the file with `tail -3 /tmp/box.log`. The new readings stand on lines of their own.

**Why.** `rest` is the part that we have not approved yet. It gets shorter with every good line, and what is left at the end is what we do not trust. We stop at the first bad line, even if good ones follow. In a file that only grows at the end, a bad line in the middle means that something unusual has happened to the card, and this program does not try to be clever about it. The lab will be.

The same `ftruncate` repairs a write that failed halfway. Then the program goes on, and the next `save` begins on a clean line.

## Step 5: Kill it

**Goal:** lose exactly what yellow has promised, and not more.

Start `./blackbox /tmp/box.log 1 10`. In the second window, wait until yellow has been on for a few seconds, and then:

```text
pi@sentinel:~ $ pkill -KILL -x blackbox
```

Start it again. A run looked like this, killed after eight readings with a batch of five:

```text
12 good lines, last: 1798136003694 22.827091
saved 5 readings, 561 bytes in the file
```

and after the restart:

```text
17 good lines, last: 1798136009761 21.813473
```

12 + 5 = 17. The three readings behind the last write were only in memory, and they are gone. That is the price from lesson 5: at most one batch. Do it a few times, also while green is on. Then nothing is missing.

What happens to the LEDs? Expected on the Pi: they go out, or stay as they were, depending on the driver. The kernel takes the pins back when a program dies, and nobody promises you a certain level. The LEDs of a dead program say nothing. Module 21 deals with that.

## Step 6: Fill up the disk

**Goal:** see red, and see it go out by itself.

A real card takes too long to fill. We make a tiny disk in memory, with room for 8 kilobytes, and use it up with zeros:

```text
$ mkdir -p /tmp/tiny
$ sudo mount -t tmpfs -o size=8k tiny /tmp/tiny
$ head -c 8192 /dev/zero > /tmp/tiny/ballast
$ ./blackbox /tmp/tiny/box.log 1 3
0 good lines, last: none
blackbox: write: No space left on device
blackbox: write: No space left on device
```

Red is on. After a few of these messages, make room from the second window with `rm /tmp/tiny/ballast`:

```text
saved 9 readings, 297 bytes in the file
```

Green. All nine readings are there, also those from the time without space. They had stayed in `waiting_`. Afterwards, stop the program and tidy up with `sudo umount /tmp/tiny`.

**Why.** The program treats a full disk like a broken network: keep the data, keep trying, and show it. (For how long? `waiting_` has no limit here. A real device needs one. In the lab, the spool has it.)

> **Pi 4B limit:** Now let it run on the card for ten minutes: `./blackbox ~/bench/box.log 2 15`. That is one write every 30 seconds, or 2,880 per day. Which row of the table in lesson 5 is that close to? Change the two numbers until even the worst case gives you ten years.

## What you built

A recorder with a checksum on every line, one write for many readings, a repair at the start, and an LED that tells you when it is safe to pull the plug. The finished program is in `~/course/code/m20-device-architecture/tutorial/blackbox.cpp`.

It only ever collects. A device that sends its readings has to take them out again at the front, while new ones arrive at the back, and a crash can come at any moment in between. That is the spool, and it is your lab.
