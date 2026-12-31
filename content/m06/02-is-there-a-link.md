# Is there a link?

**Where we are.** Lesson 1 gave you a checklist, and its lowest question comes first: does the Pi have a connection to anything? People like to skip it. They look for an hour at a program, and then somebody notices the cable. This lesson teaches the Pi to answer the question by itself, from a file, as you read the processor's temperature in module 01.

## The lamp in the hallway

In some houses a small lamp beside the light switch tells you that there is power. It doesn't say that the washing machine works. It says that it is worth trying.

A network connection has such a lamp. As soon as a cable joins two switched-on devices, their hardware exchanges a signal, even if no program sends a single byte. Many Ethernet connectors show it with a small LED. The kernel shows it with a file.

> **Key term — network interface:** one connection of a computer to a network, with a name. On the Pi, `eth0` is the Ethernet connector, and `wlan0` is the Wi-Fi radio. The third one, `lo` for **loopback**, is no hardware. Through it the Pi talks to itself.

> **Key term — carrier:** the signal from the other side. For a cable: somebody is plugged in and switched on at the far end. For Wi-Fi: the radio is connected to an access point.

## A folder for each interface

The kernel has a folder for every interface under `/sys/class/net/`, with one value in each file:

| File | Holds | Worth knowing |
|---|---|---|
| `carrier` | `1` or `0` | can't be read while the interface is switched off |
| `operstate` | `up`, `down`, `unknown` | `lo` says `unknown`: it has nothing that could be up |
| `speed` | megabits per second | `-1` without a cable; Wi-Fi gives an error |
| `address` | the MAC address | the subject of lesson 3 |

You need neither `sudo` nor a socket. Like all of `/sys`, these files aren't on the microSD card. The kernel makes up their content in the moment when you read them.

One line of the table is a trap. There are **three** cases, not two:

```text
 interface        carrier            meaning
 ------------------------------------------------------
 on,  signal      "1"                there is a link
 on,  no signal   "0"                cable out, no Wi-Fi
 switched off     read fails         nobody is looking
```

In the third case the file exists, and opening it works. Only reading it fails.

## See it in C++

For small text files C++ has something more convenient than `open` and `read`: `std::ifstream`, from `<fstream>`. You read from it as from `std::cin`, and its destructor closes the file. `std::filesystem::directory_iterator`, from `<filesystem>`, walks through the entries of a folder. `demos/link_info.cpp` uses both:

```cpp
// Lists the network interfaces and the state of their links, as the kernel reports them.
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>

// Every file in /sys/class/net/<interface>/ holds one value on one line.
std::string read_value(const std::filesystem::path& file) {
  std::ifstream in(file);
  std::string value;
  // The file exists, yet reading it can still fail: "carrier" of an interface that is
  // switched off gives an error instead of a value. So check the read, not only the open.
  if (!std::getline(in, value)) return "?";
  return value;
}

int main() {
  std::cout << std::left << std::setw(10) << "name" << std::setw(19) << "mac" << std::setw(9)
            << "state" << std::setw(9) << "carrier" << "Mbit/s\n";
  for (const auto& entry : std::filesystem::directory_iterator("/sys/class/net")) {
    const std::filesystem::path dir = entry.path();
    std::cout << std::setw(10) << dir.filename().string() << std::setw(19)
              << read_value(dir / "address") << std::setw(9) << read_value(dir / "operstate")
              << std::setw(9) << read_value(dir / "carrier") << read_value(dir / "speed") << "\n";
  }
}
```

- `std::getline(in, value)` reads one line. Its result counts as false if there was nothing to read, **or** if the file could not be opened. So one check covers both.
- `directory_iterator("/sys/class/net")` gives one entry per interface. The program needs no list of names, and works on a machine that has other ones.
- `dir / "address"` joins two parts of a path with a slash. Here `/` has nothing to do with division. `filename()` returns the last part of a path, such as `eth0`.

> **Coming from C#:** `std::ifstream` is close to `StreamReader`, without `using`: the destructor closes the file at the closing brace. And it doesn't throw if the file is missing. It becomes "false", quietly. If you don't ask, you go on with an empty string.

## Run it

This is a Pi 4B that is on Wi-Fi, with nothing in its Ethernet connector. (We replaced the two MAC addresses.)

```text
pi@sentinel:~/course/code $ ./build/m06/link_info
name      mac                state    carrier  Mbit/s
lo        00:00:00:00:00:00  unknown  1        ?
wlan0     dc:a6:32:4b:07:1f  up       1        ?
eth0      dc:a6:32:4b:07:1e  down     0        -1
```

`eth0` is switched on, and hears nothing. `wlan0` has a link. Expected on the Pi with a cable to a modern router: `eth0` says `up`, `1` and `1000`. An older router or a damaged cable gives `100`.

And this is the third case, an `eth0` that was switched off:

```text
eth0      dc:a6:32:4b:07:1e  down     ?        ?
```

`operstate` says `down` in both cases. Only `carrier` tells you whether a cable is missing or somebody switched the interface off.

> **Common mistake:** Checking only whether the file opened. Then a switched-off interface leaves the variable empty or at its old value, and the program reports a link that isn't there. If you ask whether something works, every doubt has to mean "no".

## What a link doesn't tell you

A link reaches exactly one hop: to the box at the other end of the cable. That box may have no internet. It may be a switch that nobody configured. It may be somebody's laptop. A `1` in `carrier` means only that it is worth asking the next question.

> **Pi 4B limit:** The Pi has no screen, and you reach it through the very network that you want to check. If the link goes, your SSH window is the first thing to fall silent. So a program that watches the link has to report it on the breadboard. That is the tutorial of this module.

> **On the bench:** Let the Pi take notes while you pull the cable. First you need a file for them. `mktemp` makes an empty one, with a name that nobody uses yet, so it can't overwrite anything of yours. `echo` shows you the name. Write it down:
>
> `notes=$(mktemp ~/carrier-XXXXXX); echo "$notes"`
>
> This puts `carrier` into that file, once a second, for half a minute:
>
> `for i in $(seq 30); do cat /sys/class/net/eth0/carrier; sleep 1; done > "$notes" &`
>
> Pull the Ethernet cable, wait about three seconds, put it back in. If your SSH session runs through that cable, the window freezes for a while and then continues. After half a minute, look at the notes with `cat "$notes"`. (If you had to log in again, the new session doesn't know `$notes`. Use the name that you wrote down.) Expected on the Pi: ones, then zeros, then ones again. Count the zeros. There are more of them than the seconds you waited, because after plugging in, the two sides need a moment to agree on a speed. On Wi-Fi without a cable you see only zeros, and that is right as well.

## Check yourself

1. `cat /sys/class/net/eth0/carrier` says "Invalid argument". Is the cable broken?

<details><summary>Answer</summary>You can't know. The interface is switched off, so nobody is looking for a signal. Switch it on first, and ask again.</details>

2. A program reads `carrier` of an interface called `eth7`, which doesn't exist. What does `read_value` return, and is that a good answer?

<details><summary>Answer</summary>A question mark. The file can't be opened, so <code>std::getline</code> has nothing to read. It is a good answer: the program doesn't claim anything that it doesn't know.</details>

3. `eth0` has carrier 1, and no web page opens. What have you ruled out?

<details><summary>Answer</summary>Only that there is no signal at this moment: one is arriving, so something at the other end is switched on. The cable isn't cleared of all blame. A damaged one can carry a signal, so look at <code>speed</code> too, and a loose one can fail again in a second. Everything above is still open: address, router, and the way beyond it.</details>

## Recap

- Each interface has a folder in `/sys/class/net`. `carrier` says whether a signal arrives.
- Reading can fail although opening worked. Treat a failed read as "no link".
- A link reaches one hop, and promises nothing about the rest.

There is a signal. But several devices share your home network. How does a frame get to the right one?
