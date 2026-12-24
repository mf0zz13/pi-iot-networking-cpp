# Store, forward, and a budget for the card

**Where we are.** You have a file that survives a crash, and `fsync` to make it survive a power cut. Module 17 gave you a broker that confirms every message. Now we join them: readings wait on the card while the network is down. And we find out how often you can afford to write.

## Store and forward

A post office does not throw letters away because the road is closed. It keeps them, oldest first, and sends them when the road opens. A letter leaves the pile only when the next office has signed for it.

> **Key term — store and forward:** keep every message until the next station has confirmed it, and only then delete your copy.

> **Key term — spool:** the pile. A queue on disk, first in, first out.

```text
 sensor --> memory --> spool on the card --> broker
            (a minute)     (hours)             |
                              ^                |
                              +--- PUBACK -----+
                            delete the oldest
```

The order of the steps decides what a crash can do:

| Order | Crash in between means |
|---|---|
| delete, then send | the reading is lost |
| send, wait for PUBACK, delete | the reading may be sent **twice** |

We choose the second. It is the "at least once" of module 17's QoS 1, now from the sensor to the broker. The receiver can recognise a copy, because the same device never measures the same metric twice in the same millisecond: equal `metric` and equal `time_ms` means "I have this one".

An outage can last longer than the space. A spool therefore has a limit, and a decision about what to do at the limit. Ours drops the **oldest** reading and counts it. After a week without a network, yesterday is worth more than last Wednesday. A program that keeps billing data would decide differently.

## A reading that knows its time

The topic table from module 17 says that `time_ms` is the time of the measurement, not of sending. With a spool you see why. After an outage of three hours, a thousand readings arrive within a minute.

But where does the time come from after a power cut? The Pi has no battery for its clock. Linux starts with the last time it had saved, which is behind by as long as the power was off. Once the network is there, NTP corrects the clock (module 16), and it jumps.

The steady clock from module 14 helps. It does not know the date, but it measures durations correctly from the first second. So a reading that is taken too early waits in memory, together with its steady time. When the clock is set:

```text
time_ms = wall clock now - (steady now - steady then)

Example: measured at steady 12 s, clock set at steady 95 s:
the reading is 83 s old. 07:31:23 - 83 s = 07:30:00
```

The wall clock is asked only after it is right. The lab's program does exactly this.

> **Pi 4B limit:** If the power comes back but the network does not, the clock stays wrong for hours, and those readings wait in memory only. A second power cut would lose them. The honest cure is a battery-backed clock chip. This course does without one, so we accept the gap and write it down.

## How much writing can a card take?

Flash memory wears out. Each block survives a limited number of erase cycles. Most makers of microSD cards print no number at all. One that does promises 2,500 hours of Full HD video for its 32 GB "endurance" card, at 26 megabits per second. Let us turn that into bytes:

```text
26,000,000 bits/s / 8          =  3.25 MB per second
3.25 MB * 3,600 s * 2,500 h    = 29 TB
29 TB / 32 GB                  = about 900 times full
```

29 TB is our budget, for a good card. An ordinary one may have a third of that, or less.

A reading has about 120 bytes. One every 10 seconds makes 8,640 per day, or 1 MB. That would last for 77,000 years. So where is the problem? The card does not get 120 bytes.

`demos/wear_meter.cpp` asks the kernel how many bytes really went to the card. For every partition there is a counter in `/sys`:

```cpp
// What does one reading cost the SD card? We ask the kernel's own counter of written sectors.
//   wear_meter DIR RECORDS SECONDS_BETWEEN BATCH [nosync]
// BATCH = 1 writes every record at once. BATCH = 6 collects six in memory and writes them together.
// Each write is followed by fsync(), unless you say nosync.
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

#include <chrono>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>
#include <thread>

#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

// Bytes written to the partition that holds `fd`, by every program, since the Pi started.
std::uint64_t bytes_written(int fd) {
  struct stat info{};
  if (::fstat(fd, &info) < 0) nk::throw_errno("fstat");
  const std::string path = "/sys/dev/block/" + std::to_string(major(info.st_dev)) + ":" +
                           std::to_string(minor(info.st_dev)) + "/stat";
  std::ifstream counters(path);
  std::uint64_t value = 0;
  for (int i = 0; i < 7; ++i) counters >> value;   // the 7th number is "sectors written"
  if (!counters) throw std::runtime_error("no counter in " + path + ": is DIR on the SD card?");
  return value * 512;   // this counter always uses 512-byte sectors
}

int main(int argc, char** argv) {
  if (argc != 5 && argc != 6) {
    std::cerr << "usage: wear_meter DIR RECORDS SECONDS_BETWEEN BATCH [nosync]\n";
    return 2;
  }
  try {
    const std::string path = std::string(argv[1]) + "/wear_meter.log";
    const int records = std::stoi(argv[2]);
    const std::chrono::seconds pause(std::stoi(argv[3]));
    const int batch = std::stoi(argv[4]);
    const bool sync = argc == 5;
    const std::string record(120, 'x');   // about one telemetry message

    const nk::UniqueFd fd(::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_APPEND | O_CLOEXEC, 0644));
    if (!fd) nk::throw_errno("open " + path);
    if (::fsync(fd.get()) < 0) nk::throw_errno("fsync");
    const std::uint64_t before = bytes_written(fd.get());

    std::string waiting;
    for (int i = 1; i <= records; ++i) {
      waiting += record;
      if (i % batch == 0 || i == records) {
        if (::write(fd.get(), waiting.data(), waiting.size()) != static_cast<ssize_t>(waiting.size())) {
          nk::throw_errno("write");
        }
        if (sync && ::fsync(fd.get()) < 0) nk::throw_errno("fsync");
        waiting.clear();
      }
      std::this_thread::sleep_for(pause);
    }

    const std::uint64_t cost = bytes_written(fd.get()) - before;
    const std::uint64_t payload = record.size() * static_cast<std::uint64_t>(records);
    std::cout << "our data:       " << payload << " bytes\n"
              << "card received:  " << cost << " bytes, " << cost / static_cast<std::uint64_t>(records)
              << " per record\n"
              << "ratio:          " << std::fixed << std::setprecision(1)
              << static_cast<double>(cost) / static_cast<double>(payload) << "\n";
    ::unlink(path.c_str());
  } catch (const std::exception& problem) {
    std::cerr << "wear_meter: " << problem.what() << "\n";
    return 1;
  }
}
```

- `fstat` tells us which partition a file is on. `major` and `minor` are the two parts of its number.
- The counter covers everything that is written to the partition, also by other programs. On a quiet Pi that is little, but it is not zero.

## Run it

Three ways to store 12 readings, one every 10 seconds. Each run takes two minutes:

```text
pi@sentinel:~/course/code/build/m20 $ ./wear_meter ~ 12 10 1
our data:       1440 bytes
card received:  237568 bytes, 19797 per record
ratio:          165.0
$ ./wear_meter ~ 12 10 1 nosync
our data:       1440 bytes
card received:  200704 bytes, 16725 per record
ratio:          139.4
$ ./wear_meter ~ 12 10 6
our data:       1440 bytes
card received:  77824 bytes, 6485 per record
ratio:          54.0
```

These numbers come from an empty test partition with ext4, the file system of Raspberry Pi OS. On your Pi's card, expect similar or larger ones.

120 bytes became 20,000. ext4 writes in blocks of 4,096 bytes. For one small record it writes the data block, the file's description (its size, its time) and a journal entry with a start and an end, so that the file system itself survives a power cut.

Now compare the first two runs. Leaving out `fsync` saves almost nothing! Every single `write` changes the file's description, and ext4 brings such changes to the card every five seconds anyway. What helps is the third run: **collect in memory, and write several records at once.**

> **Common mistake:** "I do not call `fsync`, so I save the card." You get the wear *and* the risk. Write rarely, and when you write, sync.

## The arithmetic

Inside the card, it gets worse. The card cannot replace 4,096 bytes in place. It works in large units of typically 4 MB. A good card collects small writes cleverly. In the worst case, a simple one moves a whole unit for every little write. The truth is between the two, and nobody tells you where. So calculate both ends, for our 29 TB:

| One write every | Writes per day | Best case, 20 kB each | Worst case, 4 MB each |
|---|---|---|---|
| second | 86,400 | 46 years | 81 days |
| 10 seconds | 8,640 | 460 years | 2 years |
| minute | 1,440 | far beyond the card's age | 13 years |
| 5 minutes | 288 | same | 66 years |

And with a card that takes only a third of our budget, two years become about nine months.

The table gives us the design. At one write per minute, even the worst case is longer than the life of the device. The price is one minute of readings, if the power fails at the wrong moment. So:

1. A new reading stays in memory first.
2. Online: send it, and forget it after the PUBACK. **The card is not touched at all.**
3. Offline: once a minute, append what has collected to the spool, and `fsync` once.
4. At a planned stop: write everything, then exit.

> **Pi 4B limit:** This is the budget for one program. Everything else on the Pi writes to the same card: system logs, updates, your own log file. A device that prints a line per reading into a log on the card has saved nothing. Log changes of state, not routine.

> **On the bench:** Watch the whole system for a minute: `awk '{print $7*512}' /sys/block/mmcblk0/stat; sleep 60; awk '{print $7*512}' /sys/block/mmcblk0/stat`. The difference is what your idle Pi writes per minute. Multiply by 525,600 for a year, and compare it with 29 TB.

## Check yourself

1. A device measures every second and appends each reading with `fsync`. Its owner "optimises" it by deleting the `fsync`. What has improved?

<details><summary>Answer</summary>Little. One write per second still changes the file all the time, and ext4 commits every five seconds. The device now writes about a fifth as often, but a power cut can cost up to half a minute of readings. Collecting a minute in memory and syncing once is better in both respects.</details>

2. The device sends a reading, the broker stores it, and the power fails before the PUBACK arrives. What does the hub see after the restart?

<details><summary>Answer</summary>The same reading a second time, with the same <code>time_ms</code>. The device did not know that it had arrived. The hub can ignore the copy.</details>

3. The interval is 10 seconds and `max_records` is 8,640. How long an outage is covered?

<details><summary>Answer</summary>8,640 × 10 s = 86,400 s = one day. After that, each new reading pushes out the oldest one.</details>

## Recap

- Delete a reading only after the PUBACK. Then a crash can duplicate it, but not lose it.
- A small write costs the card about 20 kB, with or without `fsync`. Only fewer writes help.
- One write per minute while offline, and none while online, keeps even a bad card alive.

In the tutorial you build a recorder that follows these rules, and you kill it with pleasure.
