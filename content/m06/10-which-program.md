# Which program?

**Where we are.** Lessons 2 to 9 brought the packet to the right machine. Now it is there, and the machine has to hand the reading to one of its programs. This lesson is about the number that chooses the program, and about what you learn when nobody is behind it.

## Doors in a building

The IP address brings you to the building. You still have to know which door to knock at.

> **Key term — port:** a number of 16 bits that stands for one program's door on a machine. The doors are 1 to 65535. We write the number behind the address, with a colon: `192.168.1.50:9000`. (0 is no door. Programs use it as a sign, such as "any free port" in module 08.)

> **Key term — listening:** a program has asked the kernel for a port, and waits behind it for visitors.

The visitor has to know the number beforehand. So there are agreements:

| Port | Who listens there | You meet it in |
|---|---|---|
| 22 | SSH, your login to the Pi | module 01 |
| 53 | DNS, names to addresses | module 11 |
| 443 | HTTPS, encrypted web | module 16 |
| 8883 | MQTT over TLS, your device's connection | module 17 |

Ports below 1024 are for such services, and a normal user may not listen there. We use numbers such as 9000.

The one who knocks needs a port, too, or the answer wouldn't find the way back. The kernel picks a free one with a high number. So a conversation is identified by **four** numbers: address and port on one side, address and port on the other. That is why two SSH windows to the same port 22 don't get mixed up.

## Knock by hand

**nc**, short for netcat, joins your keyboard to the network. You installed it in lesson 1. In one SSH window, listen:

```text
$ nc -l 9000
```

In a second one, knock and send a reading. Put your Pi's address in place of `192.168.1.50`:

```text
$ echo temp=21.50 | nc -N -v 192.168.1.50 9000
Connection to 192.168.1.50 9000 port [tcp/*] succeeded!
```

The first window prints `temp=21.50`, and both programs end. `-l` means "listen", `-v` makes `nc` say what it does, and `-N` means "hang up when the input is finished".

## See it in C++

Which doors on your Pi are open? The kernel lists all TCP sockets in `/proc/net/tcp`. (TCP is one of two ways to send. Lesson 11 compares them.)

> **Key term — socket:** one end of a conversation, or a door behind which somebody waits. In module 07 you create your own.

`demos/listening_ports.cpp`:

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

- The fourth column is the state. `0A` stands for "listening". Conversations that are running have other codes.
- `local` looks like `00000000:2328`. The address is backwards, as in lesson 8. The port is **not**: `0x2328` is 9000. The kernel turns the port round before it prints it, and leaves the address alone. So read the address in pairs from the right, and the port from the left, as it stands.
- `std::string_view(local).substr(0, colon)` is a view of the part before the colon. Nothing is copied.

## Run it

We left `nc -l 9000` running in one window and `nc -l 127.0.0.1 8080` in another:

```text
pi@sentinel:~/course/code $ ./build/m06/listening_ports
port 9000 on 0.0.0.0   (file says 00000000:2328)
port 8080 on 127.0.0.1   (file says 0100007F:1F90)
```

The addresses make a difference. `0.0.0.0` means "on all my interfaces": anybody who reaches the Pi can knock. `127.0.0.1` means that only programs on the Pi itself get to that door.

On your Pi there is also a line for port 22. You are logged in through it.

The standard tool for this question is **ss**: `-t` for TCP, `-l` for listening, `-n` for numbers.

```text
$ ss -tln
State  Recv-Q Send-Q Local Address:Port Peer Address:Port
LISTEN 0      1            0.0.0.0:9000      0.0.0.0:*
LISTEN 0      1          127.0.0.1:8080      0.0.0.0:*
```

It may show more lines than our program, because IPv6 sockets stand in a second file, `/proc/net/tcp6`.

## What a closed door tells you

> **Safety:** Knock only at your own machines. Trying doors on other people's computers may be against the law, even if nobody opens.

Knock where nobody listens. The three answers below come from the practice network, and they mean three different things:

| `nc -v` says | After | What happened | Look at |
|---|---|---|---|
| `Connection refused` | at once | an answer came: "nobody is behind that door" | `ss -tln` over there: does a program listen on this port, and on this address? |
| `No route to host` | 3 seconds | nobody in the room answered the ARP question | is the machine on? the right address? |
| `timed out` | as long as you wait | the packets vanish without a word | a firewall, or a machine far away that is off |

We knocked at the laptop, where no program listened, then at `192.168.1.99`, and then at the server. For the third one we let the router throw the packets away, and gave `nc` a limit of five seconds, with `-w 5`. Without a limit you may wait for more than two minutes. (The second case is the one in which `ping` said "Destination Host Unreachable" in lesson 3.)

```visual
file: three-knocks.html
caption: Choose an ending. How far does the knock get, and who answers?
text: The Pi knocks. In its room stand the laptop (192.168.1.23), an address that no machine has (192.168.1.99), and the router (192.168.1.1). The server (203.0.113.10) is far away, behind the router. Three fields show what nc says, after what time, and who answered. You choose one of three cases, with two steps each.
  Refused: the knock reaches the laptop, but no program waits behind port 9000. The laptop itself answers, and nc says "Connection refused" at once. So the way there and back works.
  No route: the Pi needs a MAC address first, so it asks the room who has .99. The question reaches the laptop and the router, and the place of .99 stays empty. Nobody answers. After 3 seconds nc says "No route to host". The knock has never left the Pi.
  Silence: the knock is for the server, and gets as far as the router. The router throws it away and tells nobody. nc waits until its own limit of 5 seconds is over, and says "timed out". Nobody has answered.
  Something comes back only in the first case. The picture is a simulation of the three knocks in the table.
```

> **Common mistake:** Being annoyed by "Connection refused" and checking the cable. It is the best of the three. An answer came back, so the way there and back works. Go to the other end, and look with `ss -tln`. The program may not run, or listen on another port. It may also run, and listen only on `127.0.0.1`. And if it stands there on the right port and address, ask for a firewall: one that turned visitors away gave us exactly the same words.

> **Pi 4B limit:** Every open port is a door into a small computer that nobody watches. The Pi has no lamp that shows them. So make a habit of looking at `ss -tln`, and let a service listen on `127.0.0.1` if nobody outside needs it.

## Knock from the laptop

The `nc` from lesson 1 is on the Pi. The laptop needs a tool of its own:

| Laptop | To knock | To listen (lesson 11) |
|---|---|---|
| Linux | `nc`. If it is missing, on Debian and Ubuntu: `sudo apt install netcat-openbsd` | `nc -l 9000` |
| macOS | `nc`, already there | `nc -l 9000` |
| Windows | `Test-NetConnection`, already there. It sends no data | `ncat -l 9000`, from the free program Nmap |

If something fails between the two machines, go through these four points in order:

1. **The Pi alone.** Do the same in two SSH windows at `PI-ADDRESS`, as in "Knock by hand". If that works, the commands are right, and you go on with point 2. It proves nothing about the network.
2. **The address.** Ask for it again, as in lesson 3.
3. **The network.** Are both in the same one? A guest Wi-Fi often keeps devices apart.
4. **The firewall** of the machine that listens. If the laptop asks whether `nc` or `ncat` may accept connections, allow it for your private network only.

> **On the bench:** Listen on your Pi with `nc -l 9000`, and knock from the laptop. On Linux or macOS: `echo hello | nc PI-ADDRESS 9000`, and end it with Ctrl-C. On Windows: `Test-NetConnection PI-ADDRESS -Port 9000`. Take the number and not the name, or you can't tell a name that isn't found from a closed door. Then listen with `nc -l 127.0.0.1 9000`, and try again. What does the laptop say now, and why? Stop the listener with Ctrl-C at the end.
>
> Without a laptop, knock from a second SSH window, but at `PI-ADDRESS`, both times. The Pi gives itself the same two answers. Only a firewall or a fault between two machines can't show up this way.

## Check yourself

1. You see `0100007F:1F90` with the state `0A`. What is that?

<details><summary>Answer</summary>A program that listens on 127.0.0.1, port 8080 (<code>0x1F90</code>). Only programs on the same machine can reach it.</details>

2. "Connection refused": is your router working?

<details><summary>Answer</summary>If the target is in your own network, the router proper was never involved. If it is far away, an answer came back through it, so it does its work. In both cases go to the other machine next, and look with <code>ss -tln</code> who listens there.</details>

3. The Pi listens on `127.0.0.1:9000`, and the laptop knocks at the Pi's address `192.168.1.50:9000`. What does the laptop get?

<details><summary>Answer</summary>"Connection refused". The machine is there, but behind that door on that address nobody waits.</details>

## Recap

- The port chooses the program. Four numbers identify a conversation.
- `ss -tln` and `/proc/net/tcp` show who listens. `0.0.0.0` is open to all, `127.0.0.1` only to the Pi itself.
- Refused: an answer, but nobody at this address and port. No route: no answer from the room. Silence: something swallows the packets.

The reading has arrived in a program. Did the sender find out? That depends on how it was sent.
