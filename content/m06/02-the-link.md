# The link: MAC addresses, switches and the first hop

**Where we are.** Lesson 1 showed the reading wrapped in three envelopes. The outermost is the frame, and it has one job: to reach the next device on the same cable or Wi-Fi. This lesson asks what the Pi must know to fill in that envelope. It uses files under `/sys`, like the CPU temperature in module 01.

## One room, many devices

Picture a room full of people who all wear name tags. You can call to anyone in the room by the name on the tag. You cannot call to someone in another building. A **local network** is such a room. Yours holds the Pi, your laptop, your phone and one side of your router.

> **Key term — Network interface:** one connection from a computer to a network, with a name. On the Pi, `eth0` is the Ethernet connector and `wlan0` is the Wi-Fi radio. A third one, `lo` for **loopback**, is not hardware. It is how the Pi talks to itself.

> **Key term — MAC address:** the name tag. Six bytes, written in hex as `dc:a6:32:4b:07:1e`. The manufacturer gives one to each interface, so a Pi has two: one for `eth0` and one for `wlan0`. The first three bytes name the manufacturer.

The box in the middle that connects the cables is a **switch**. It reads the destination MAC address of each frame and sends the frame out through the right connector. A home router is usually three devices in one case: a switch, a Wi-Fi access point and the actual router. Lesson 4 is about the last one.

## The frame header, exactly

```text
 bytes  0        5 6       11 12  13 14 ...
       +----------+----------+------+-----------+
       | to (MAC) | from(MAC)| type | the packet|
       +----------+----------+------+-----------+
```

These are the 14 bytes from lesson 1. The type says what is inside; `0x0800` means an IPv4 packet. Wi-Fi uses a different header on the air, but Linux shows you this one for both.

There is one special destination: `ff:ff:ff:ff:ff:ff`, the **broadcast** address. A frame sent there goes to every device in the room.

## How does the Pi know the laptop's MAC address?

Your program knows an IP address, such as `192.168.1.23`. The frame needs a MAC address. The Pi asks the whole room: "Who has 192.168.1.23?" The owner answers with its MAC address. The Pi remembers the answer for a while, so it doesn't have to ask for every frame.

This question and answer is called **ARP**, the Address Resolution Protocol. The remembered answers are the **neighbour table**.

You can watch it happen. **ping** sends a small "are you there?" packet and reports how long the echo takes. **tcpdump** prints the frames that pass through an interface. Install it now, together with a tool for lesson 5:

```text
$ sudo apt install -y tcpdump netcat-openbsd
```

Open two SSH windows to the Pi. In the first, start the recorder. It needs `sudo`, because it sees the traffic of every program on the machine:

```text
$ sudo tcpdump -e -n -t -i eth0 arp or icmp
```

`-e` shows the frame header, `-n` shows numbers instead of names, `-t` leaves out the time, `-i` picks the interface. `arp or icmp` filters: only ARP, and the echo messages that ping uses. If your Pi is on Wi-Fi, write `wlan0`. In the second window, ping your laptop once. In the practice network:

```text
$ ping -c 1 192.168.1.23
PING 192.168.1.23 (192.168.1.23) 56(84) bytes of data.
64 bytes from 192.168.1.23: icmp_seq=1 ttl=64 time=0.069 ms
```

And the recorder shows four frames (long lines, shortened here with `...`):

```text
dc:a6:32:4b:07:1e > ff:ff:ff:ff:ff:ff, ethertype ARP ...
    Request who-has 192.168.1.23 tell 192.168.1.50
a4:c3:f0:5d:88:21 > dc:a6:32:4b:07:1e, ethertype ARP ...
    Reply 192.168.1.23 is-at a4:c3:f0:5d:88:21
dc:a6:32:4b:07:1e > a4:c3:f0:5d:88:21, ethertype IPv4 ...
    192.168.1.50 > 192.168.1.23: ICMP echo request
a4:c3:f0:5d:88:21 > dc:a6:32:4b:07:1e, ethertype IPv4 ...
    192.168.1.23 > 192.168.1.50: ICMP echo reply
```

The question goes to everybody, the answer comes to the Pi alone, and then the ping can travel. Stop tcpdump with Ctrl-C. The table now holds the answer:

```text
$ ip neigh
192.168.1.23 dev eth0 lladdr a4:c3:f0:5d:88:21 REACHABLE
```

A real network answers in about 0.2 to 1 ms by cable and in several milliseconds over Wi-Fi. If you see no ARP frames, the Pi already knew the answer. If the ping gets no answer at all, your laptop's firewall may be ignoring it; ping the router instead.

> **Safety:** Record and probe only your own machines on your own network. At work, at school or in a café the traffic is not yours, and recording it may be illegal.

## See it in C++

The kernel publishes the state of every interface as small text files, one value per file: `/sys/class/net/eth0/address`, `/sys/class/net/eth0/carrier` and so on. No socket and no `sudo` needed.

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

The lines that matter:

- `std::ifstream` is a file that you read like `std::cin`. For a small text file it is more convenient than `open` and `read` from module 01, and its destructor closes the file.
- `std::filesystem::directory_iterator` walks through the entries of a folder. Each entry in `/sys/class/net` is one interface, so we need no list of names in the program.
- `dir / "address"` joins two parts of a path with a `/`. `filename()` is the last part.
- `if (!std::getline(in, value)) return "?";` checks the **read**. The file `carrier` exists even for an interface that is switched off, and opening it works. Reading it then fails. A program that checks only the open would go on with an empty string.

`carrier` is the most useful of these files. It is `1` when the interface hears a partner at the other end, and `0` when the cable is out or Wi-Fi is not connected.

## Run it

```text
$ g++ -std=c++20 -Wall -Wextra -Wpedantic \
    m06-how-networks-work/demos/link_info.cpp -o /tmp/link_info
$ /tmp/link_info
name      mac                state    carrier  Mbit/s
wlan0     dc:a6:32:4b:07:1f  down     ?        ?
eth0      dc:a6:32:4b:07:1e  up       1        10000
lo        00:00:00:00:00:00  unknown  1        ?
```

This is the practice network: `wlan0` is switched off, and the software cable claims 10000. On the Pi, expect `1000` for `eth0` with a good cable and a modern router. `100` often means a damaged cable. Wi-Fi shows `?`, because its speed changes all the time and the kernel gives no single value here. With the cable out, `eth0` may show `-1`, the kernel's way to say "unknown".

The command line has the same information. `ip -br link` prints one short line per interface.

> **Common mistake:** Taking `carrier = 1` for "the internet works". It says that the first cable or radio link works, and nothing about the rest of the journey.

> **On the bench:** With the Pi reachable over Wi-Fi, run `link_info`, plug an Ethernet cable in or out, and run it again. Watch the `carrier` column of `eth0`. In the tutorial an LED will do the watching.

## Check yourself

1. Your Pi sends a reading to a server in another country. Is the server's MAC address in the frame?

<details><summary>Answer</summary>No. MAC addresses matter only within one local network. The frame is addressed to the router, which is in the same room as the Pi. Lesson 4 shows it.</details>

2. Why is the ARP question sent to `ff:ff:ff:ff:ff:ff`?

<details><summary>Answer</summary>Because the Pi does not know the right MAC address yet; that is what it is asking for. So it must ask everybody.</details>

3. `link_info` prints `?` as the carrier of `wlan0`. Did the program fail to find the file?

<details><summary>Answer</summary>Not necessarily. In the run above the file was there, but the interface was switched off, and then reading <code>carrier</code> gives an error. The program treats both cases as "no value".</details>

## Recap

- A frame carries a "to" and a "from" MAC address and is valid in one local network only.
- ARP turns an IP address of a neighbour into its MAC address. `ip neigh` shows what the Pi has learned.
- `/sys/class/net/<interface>/` gives link state as text. Check the read, not only the open.

The Pi asked for the laptop's MAC address because the laptop is in the same room. But how did it know that? The answer is in the IP address, and it takes one bitwise AND.
