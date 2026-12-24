# Ports, TCP and UDP: the right program, and did it arrive?

**Where we are.** Lessons 2 to 4 brought the packet to the right machine: frame by frame, through routers and NAT. Now the machine must hand the reading to one of its programs. In this lesson you send a reading yourself, with ready-made tools, and watch every frame of it. In module 07 your own C++ program takes the place of the tool.

## Doors in a building

The IP address brings you to the building. The **port** is the number on the door. A program that offers a service waits behind an agreed door. That is called **listening**. The other side must know the number in advance.

| Port | Service | You meet it in |
|---|---|---|
| 22 | SSH, your login to the Pi | module 01 |
| 53 | DNS, names to addresses | module 11 |
| 443 | HTTPS, encrypted web | module 16 |
| 8883 | MQTT over TLS, Sentinel's encrypted connection | module 17 |

Ports below 1024 are for well-known services, and a program normally needs administrator rights to listen there. We use numbers such as 9000.

The side that starts the conversation needs a port too, so that the answers find their way back. The system picks a free one with a high number. A conversation is therefore identified by four numbers: address and port on one side, address and port on the other. That is how your Pi can hold two SSH sessions on the same port 22.

## Two ways to send

The transport layer offers two services. You choose one for each task.

> **Key term — TCP:** a conversation. Both sides agree to talk before any data flows. The receiver confirms what arrived, lost pieces are sent again, and everything comes out in the order in which it went in.

> **Key term — UDP:** a postcard. One packet, called a **datagram**, goes out. Nobody agrees first, nobody confirms. It arrives, or it does not, and the sender is not told.

| | TCP | UDP |
|---|---|---|
| Before the first byte | three frames to agree | nothing |
| Lost data | sent again automatically | gone |
| Order | kept | may change |
| Nobody listening? | the sender gets an error | the sender may never notice |
| Header | 20 bytes or more | 8 bytes |
| Good for | commands, files, web, MQTT | discovery, DNS, live audio |

TCP confirms that the bytes reached the other **machine**. It does not confirm that the program there did something useful with them.

## Send a reading by hand

**nc**, short for netcat, connects your keyboard to the network. You installed it in lesson 2. Open three SSH windows to the Pi. Replace `192.168.1.50` with your Pi's address.

Window 1 listens:

```text
$ nc -l 9000
```

Window 2 records. When a machine talks to itself, the frames pass through `lo`:

```text
$ sudo tcpdump -n -q -t -i lo port 9000
```

Window 3 sends one reading. `-N` means "hang up when the input ends", and `-v` makes nc say what it does:

```text
$ echo temp=21.50 | nc -N -v 192.168.1.50 9000
Connection to 192.168.1.50 9000 port [tcp/*] succeeded!
```

Window 1 prints `temp=21.50`. Window 2 shows what it took:

```text
IP 192.168.1.50.36830 > 192.168.1.50.9000: tcp 0
IP 192.168.1.50.9000 > 192.168.1.50.36830: tcp 0
IP 192.168.1.50.36830 > 192.168.1.50.9000: tcp 0
IP 192.168.1.50.36830 > 192.168.1.50.9000: tcp 11
IP 192.168.1.50.9000 > 192.168.1.50.36830: tcp 0
IP 192.168.1.50.36830 > 192.168.1.50.9000: tcp 0
IP 192.168.1.50.9000 > 192.168.1.50.36830: tcp 0
IP 192.168.1.50.36830 > 192.168.1.50.9000: tcp 0
```

That is the whole output. tcpdump does not say what each line is for, so here is our explanation:

| Line | Sent by | Meaning |
|---|---|---|
| 1, 2, 3 | sender, listener, sender | both sides agree to talk |
| 4 | sender | the reading |
| 5 | listener | "got it" |
| 6 | sender | goodbye |
| 7 | listener | "got it", and goodbye from this side too |
| 8 | sender | "got it" |

The number after `tcp` counts the application bytes, so only one frame of eight carries data. The first three are the **three-way handshake**. On a slow line, the handshake is the time you wait before anything happens. That is why a device keeps one connection open and does not start a new one for each reading.

Now UDP. Stop the listener and start it again as `nc -u -l 9000`. Then send. `-u` chooses UDP. UDP has no "hang up", so `-N` does not help here; `-q0` ends nc as soon as its input ends. (`-q` was added by Debian. The `nc` on a Mac does not have it, so send from the Pi.)

```text
$ echo temp=21.50 | nc -u -q0 192.168.1.50 9000
```

The recorder shows one line:

```text
IP 192.168.1.50.42121 > 192.168.1.50.9000: UDP, length 11
```

One frame against eight. Stop the listener with Ctrl-C and send again. `nc` reports nothing at all, although nobody received the reading. That is UDP.

> **Common mistake:** Leaving `nc -u -l` running and sending twice. The second reading does not appear. The listener ties itself to the first sender, address and port, and every new `nc` sends from a new port. The network is fine. Restart the listener before each test. In module 10 you write a listener that hears everybody.

## What errors tell you

Try the same with TCP and no listener. These are real answers from the practice network:

| Message | What happened | Where to look |
|---|---|---|
| `Connection refused` | The machine answered: no program listens there | program not started, or wrong port |
| `No route to host` | Nobody in the local network answered the ARP question | machine off, or wrong address |
| (long silence, then a timeout) | Packets vanish | a firewall, or a machine far away that is down |

"Refused" is good news. It means that link, address and route all work.

## See it in C++

Which doors on your Pi are open? The kernel lists every TCP socket in `/proc/net/tcp`. A **socket** is one end of a conversation; module 07 creates them.

```cpp
// Lists the TCP ports on which some program of this machine is waiting for visitors.
#include <charconv>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>

std::optional<std::uint32_t> parse_hex(std::string_view text) {
  std::uint32_t value = 0;
  const char* const end = text.data() + text.size();
  const auto [stopped_at, error] = std::from_chars(text.data(), end, value, 16);
  if (error != std::errc{} || stopped_at != end) return std::nullopt;
  return value;
}

std::string address_text(std::uint32_t raw) {
  return std::to_string(raw & 0xFF) + '.' + std::to_string(raw >> 8 & 0xFF) + '.' +
         std::to_string(raw >> 16 & 0xFF) + '.' + std::to_string(raw >> 24);
}

int main() {
  std::ifstream table("/proc/net/tcp");
  std::string line;
  std::getline(table, line);   // column titles

  while (std::getline(table, line)) {
    std::istringstream columns(line);
    std::string number, local, remote, state;
    columns >> number >> local >> remote >> state;
    if (state != "0A") continue;   // 0A is the kernel's code for LISTEN

    const std::size_t colon = local.find(':');   // "00000000:0016" is address:port
    if (colon == std::string::npos) continue;
    const auto address = parse_hex(std::string_view(local).substr(0, colon));
    const auto port = parse_hex(std::string_view(local).substr(colon + 1));
    if (!address || !port) continue;
    std::cout << "port " << *port << " on " << address_text(*address) << "   (file says " << local << ")\n";
  }
}
```

The lines that matter:

- `state != "0A"` keeps only the sockets that listen.
- `local` looks like `00000000:2328`. The address is backwards, as in lesson 4. The port is **not**: `0x2328` is 9000. The kernel converts the port before printing, but not the address.
- `0.0.0.0` as a listening address means "all my interfaces". `127.0.0.1` would mean "only for programs on this machine".

## Run it

Leave `nc -l 9000` running in window 1:

```text
$ g++ -std=c++20 -Wall -Wextra -Wpedantic \
    m06-how-networks-work/demos/listening_ports.cpp -o /tmp/listening_ports
$ /tmp/listening_ports
port 9000 on 0.0.0.0   (file says 00000000:2328)
$ ss -tln
State  Recv-Q Send-Q Local Address:Port Peer Address:PortProcess
LISTEN 0      1            0.0.0.0:9000      0.0.0.0:*
```

On your Pi there is also a line for port 22. That is the SSH server you are logged in through. **ss** is the standard tool for this question: `-t` TCP, `-l` listening, `-n` numbers. IPv6 sockets are in a second file, `/proc/net/tcp6`, so `ss` may show more lines than our demo.

## See the frames in a window: Wireshark

tcpdump can save frames in a file, and **Wireshark**, a free program for your laptop, shows them with every layer unfolded. On the Pi:

```text
$ sudo tcpdump -i lo -w /tmp/reading.pcap port 9000
```

Send a reading, stop with Ctrl-C, and copy the file. On your laptop:

```text
scp pi@sentinel.local:/tmp/reading.pcap .
```

Open it in Wireshark and click on the frame with 11 bytes of data. You will find the envelopes from lesson 1, and `temp=21.50` in plain text. Anyone on the path can read it in the same way. Module 16 puts a stop to that.

> **On the bench:** Send a real reading to your laptop. On the laptop run `nc -l 9000` (Linux, macOS). On the Pi: `cat /sys/class/thermal/thermal_zone0/temp | nc -N LAPTOP-ADDRESS 9000`. If it hangs, the laptop's firewall is asking for permission. On Windows, let the Pi listen, and test from PowerShell with `Test-NetConnection sentinel.local -Port 9000`.

## Check yourself

1. You get `Connection refused` when connecting to a server. Is your router working?

<details><summary>Answer</summary>Yes, almost certainly. A machine at the other end answered, so packets travel in both directions. Look at the program and the port.</details>

2. In `/proc/net/tcp` you see `0100007F:1F90` with state `0A`. What is it?

<details><summary>Answer</summary>A program listening on 127.0.0.1, port 8080 (0x1F90). Only programs on the same machine can reach it.</details>

3. Sentinel must receive the command "turn on the red LED". TCP or UDP?

<details><summary>Answer</summary>TCP. A lost command would go unnoticed with UDP, unless you build confirmation yourself.</details>

## Recap

- A port selects the program. Four numbers identify a conversation: two addresses and two ports.
- TCP confirms and repeats, at the price of extra frames. UDP sends once and forgets.
- `nc` sends by hand, `ss` shows who listens, `tcpdump` and Wireshark show what really travelled.

You can now follow a reading all the way, and check each stage by hand. In the tutorial the Pi checks the first stages itself, and shows the result on the three LEDs.
