# One whole day

**Where we are.** With the proxy from lesson 2 you can play a bad hour. But some illnesses don't show in an hour. A program that forgets one descriptor per lost connection runs for days, and then it says "Too many open files" in a place that has nothing to do with the cause. This lesson is about letting the device run for a long time, and above all about what to write down meanwhile and how to read it.

## A dripping tap

Put a glass under a dripping tap and look at it after a minute: empty. After an hour: a little wet. After a night it runs over. No single look tells you that it will. Two looks and a clock do: so much water in so much time, and the glass is this big.

> **Key term — soak test:** running the finished system for a long time under ordinary load, while recording how much of each limited thing it uses.

The program does nothing special during that time. That is the point. It is the longest and the laziest test of all, and it finds what no other test finds.

## What to watch on this board

Ask for everything that is limited: how much is there, and how would I see it run out?

| What | Where to look | Healthy | Ill |
|---|---|---|---|
| memory | `VmRSS` in `/proc/PID/status` | rises for the first minutes, then level | climbs all day |
| descriptors | number of entries in `/proc/PID/fd` | the same after every reconnect | one more each time |
| temperature | `/sys/class/thermal/…/temp` | follows the room | 80 °C and above |
| spool | size of the file, `waiting` on the page | grows in an outage, then back to 0 | never gets back to 0 |
| lost data | `dropped` on the page | 0 | anything else |
| reconnects | the journal | you can explain each one | many at night |
| restarts | `uptime_s` on the page, the PID | only when you pulled the plug | it began again by itself |
| the card | `df -h /`, size of the journal | hardly moves | will be full next month |

Reconnects are counted by the journal already. The state machine logs each change, so `grep` can count:

```text
$ journalctl -u sentinel --since today | grep -c -- '--ConnectionLost'
```

(The `--` alone tells `grep` that no options follow, because our text starts with dashes itself.)

> **Pi 4B limit:** At 80 °C the processor slows itself down to protect itself. In a closed box, in summer, a Pi gets there. `vcgencmd get_throttled` tells you whether it has happened since the start. `throttled=0x0` means never. Bit 18, as in `0x40000`, means "it has been slowed down", and bit 16, `0x10000`, "the supply voltage has been too low". The second one is common, and it is the cable or the power supply, not your code.

## Level, or climbing?

Memory never stands still. It jumps by a few kilobytes all the time. If you compare two single values, you see whatever you are afraid of. Three habits help:

1. **Ignore the beginning.** In the first minutes every program collects things it will need for ever: libraries, buffers, the first connection. That is warm-up, not a leak.
2. **Compare averages, not values.** The average over six hours hardly jumps.
3. **Convert to "per day", and divide.** 30 descriptors more per day is nothing or a disaster. It depends on the limit. `ulimit -n` shows it, normally 1024 for a program, so you have about a month.

The third habit turns a feeling into a date.

## See it in C++

`demos/trend.cpp` reads a record in CSV form (one line per moment, commas between the values), skips the first quarter as warm-up, and compares the second quarter with the last one.

```cpp
// Reads a soak record and answers for every column: is it level, or does it climb?
//   trend FILE.csv         the first line holds the names, the first column is the time in seconds
//   trend example          prints an invented record of 24 hours with one illness in it
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

std::vector<std::string> split(const std::string& line) {
  std::vector<std::string> cells;
  std::istringstream text(line);
  for (std::string cell; std::getline(text, cell, ',');) cells.push_back(cell);
  return cells;
}

// A healthy device, one line per minute, apart from this: every lost connection (every 45 minutes)
// leaves one descriptor open.
void example() {
  std::cout << "time_s,memory_kb,descriptors,cpu_c\n";
  for (int minute = 0; minute < 24 * 60; ++minute) {
    const int memory = 9800 + 400 * std::min(minute, 60) / 60 + minute % 7 * 8;   // warm-up, then level
    const int descriptors = 17 + minute / 45;
    const double cpu = 51 + 3 * std::sin(minute / 1440.0 * 6.283) + minute % 5 * 0.4;
    std::cout << minute * 60 << "," << memory << "," << descriptors << "," << cpu << "\n";
  }
}

double average(const std::vector<double>& values, std::size_t from, std::size_t to) {
  double sum = 0;
  for (std::size_t i = from; i < to; ++i) sum += values[i];
  return sum / static_cast<double>(to - from);
}

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: trend FILE.csv | trend example\n";
    return 2;
  }
  if (std::string(argv[1]) == "example") return example(), 0;

  std::ifstream file(argv[1]);
  std::string line;
  if (!std::getline(file, line)) {
    std::cerr << "cannot read " << argv[1] << "\n";
    return 1;
  }
  const std::vector<std::string> names = split(line);
  std::vector<std::vector<double>> columns(names.size());
  while (std::getline(file, line)) {
    const std::vector<std::string> cells = split(line);
    if (cells.size() != names.size()) continue;            // the power went off in this line
    std::vector<double> numbers;
    try {
      for (const std::string& cell : cells) numbers.push_back(std::stod(cell));
    } catch (const std::exception&) {
      continue;                                            // "-": there was no answer
    }
    for (std::size_t i = 0; i < numbers.size(); ++i) columns[i].push_back(numbers[i]);
  }
  const std::size_t rows = columns[0].size();
  if (rows < 8) {
    std::cerr << "too short: " << rows << " usable lines\n";
    return 1;
  }

  // The first quarter is warm-up. We compare the second quarter with the last one, because single
  // values jump and averages do not.
  const std::size_t quarter = rows / 4;
  const double days = (average(columns[0], rows - quarter, rows) - average(columns[0], quarter, 2 * quarter)) / 86400;
  std::cout << std::left << std::setw(13) << "column" << std::right << std::setw(9) << "lowest" << std::setw(9)
            << "highest" << std::setw(9) << "early" << std::setw(9) << "late" << std::setw(11) << "per day\n";
  for (std::size_t i = 1; i < names.size(); ++i) {
    const auto [lowest, highest] = std::minmax_element(columns[i].begin(), columns[i].end());
    const double early = average(columns[i], quarter, 2 * quarter), late = average(columns[i], rows - quarter, rows);
    std::cout << std::left << std::setw(13) << names[i] << std::right << std::fixed << std::setprecision(1)
              << std::setw(9) << *lowest << std::setw(9) << *highest << std::setw(9) << early << std::setw(9)
              << late << std::setw(10) << std::showpos << (late - early) / days << std::noshowpos << "\n";
  }
}
```

- `cells.size() != names.size()` skips a line that ends in the middle. If you pull the plug, the record is torn as well, just like the last record of the spool in module 20.
- A line with a `-` in it is skipped too. The recorder writes that when the device did not answer. It is worth looking at, but it is not a number.
- The two quarters lie half a record apart, so the change is divided by that time, in days.
- `example` invents a record. It is honest about it: a healthy device plus one illness that we know.

## Run it

```text
$ ./build/m23/trend example > /tmp/example.csv
$ head -3 /tmp/example.csv
time_s,memory_kb,descriptors,cpu_c
0,9800,17,51
60,9814,17,51.4131
$ ./build/m23/trend /tmp/example.csv
column          lowest  highest    early     late   per day
memory_kb       9800.0  10248.0  10224.1  10224.0      -0.1
descriptors       17.0     48.0     28.5     44.5     +32.0
cpu_c             48.0     55.6     53.7     49.9      -7.7
```

Three columns, three stories. The memory looks bad if you compare the lowest with the highest, almost half a megabyte. It was warm-up: early and late are the same. The descriptors climb by 32 a day. That is the dripping tap: one for each lost connection, every 45 minutes. After a month the program could no longer open a connection.

And the temperature? −7.7 a day, so in a week the Pi freezes? No. The afternoon was warm and the night was cool. Anything that follows the sun needs whole days to compare, 24 hours with 24 hours. A tool computes, and you have to think.

> **Common mistake:** Watching with too many eyes. A recorder that writes ten lines per second heats the Pi, fills the card and wears it out. Then you measure your measuring. One line per minute is enough for a whole day: about 100 kB.

## Pull the plug, and mean it

In the middle of the soak, the plug has to go out. Not `sudo reboot`, which says goodbye politely. What do you expect afterwards? From the design of modules 20 to 22:

| Moment of the power cut | Lost at most |
|---|---|
| online, nothing waiting | the reading that was on its way, or none |
| in an outage | what was not yet saved, up to `save_every_s` = 60 s, so 6 readings |
| always | what nobody measured: from the cut until the service runs again |

The last line is not a loss of data. There was no data. But in the list of readings it looks the same: a hole. So you will see exactly one hole for every pulled plug, about as long as a boot. Two holes, or a hole of ten minutes, need an explanation. And some readings may come twice, because the spool marks readings as delivered only once per minute.

> **Safety:** Pulling the plug can damage the file system on the card, even if your program does everything right. The rest of Linux writes too. Have a second card, or at least a copy of your work in another place, before you start. Pull it a few times, not a hundred.

> **On the bench:** Count the descriptors of the running device: `sudo ls /proc/$(pgrep -x sentinel)/fd | wc -l`. Restart the broker with `sudo systemctl restart mosquitto`, wait for green, and count again. Is it the same number?

## Check yourself

1. Memory rises from 9.8 to 10.2 MB in the first ten minutes. A leak?

<details><summary>Answer</summary>You cannot know yet. That is the warm-up. Compare averages from later times, for example hours 6 to 12 with hours 18 to 24.</details>

2. After 24 hours, <code>waiting</code> is 0, <code>dropped</code> is 0, and the PID is another one than yesterday. Has the device passed?

<details><summary>Answer</summary>Only if you pulled the plug or restarted it. Otherwise it crashed or was killed by the watchdog, and came back. Look into the journal around the moment when <code>uptime_s</code> became small.</details>

3. The descriptors climb by 5 per day, and the limit is 1024. The device starts with 20. When does it fail?

<details><summary>Answer</summary>After about 200 days, 1004 divided by 5. Long enough to have forgotten everything about the program. Repair it now.</details>

## Recap

- A soak test watches every limited thing: memory, descriptors, heat, card, spool.
- Skip the warm-up, compare averages, convert to "per day" and then to a date.
- Every pulled plug may cost one hole of about one boot. Every other hole needs an explanation.

You will build the recorder in the tutorial. First, the device leaves your home network.
