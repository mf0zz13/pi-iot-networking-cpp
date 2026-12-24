# Leaving home: routers, DHCP and NAT

**Where we are.** In lesson 3 the Pi compared network bits and found that the server is far away. It must hand the packet to the router. Two questions are open. How does the Pi know which machine is the router? And how can an answer come back to a private address that millions of homes share?

## A router is a post office

A **router** is a machine with interfaces in two or more networks, which passes packets from one to the other. Your home router has one foot in your home and one in your provider's network. It works like a post office. It reads the destination, picks the next post office in the right direction, and sends the packet on. No router knows the whole route. Each knows only the next hop.

> **Key term — Default gateway:** the router to which a machine sends everything that is not for its own network.

Look at the Pi's list of directions:

```text
$ ip route
default via 192.168.1.1 dev eth0
192.168.1.0/24 dev eth0 proto kernel scope link src 192.168.1.50
```

Read the second line first: "192.168.1.0/24 is on `eth0`; deliver directly". The first line says: "everything else goes via 192.168.1.1". That is the near-or-far decision from lesson 3, as the kernel stores it. Your Pi prints a few more words on each line, such as `proto dhcp` and `metric 100`. The metric matters only when there are two default routes: the lower number wins.

## The first hop, exactly

The packet and the frame now have different destinations:

```text
 frame    from Pi's MAC        to ROUTER's MAC
   packet   from 192.168.1.50    to 203.0.113.10
```

The Pi uses ARP to ask for the router's MAC address, not the server's. The recorded frame from lesson 1 shows this. Its first six bytes are `3c 84 6a 10 22 01`, the router. The server's IP address, `cb 00 71 0a`, is further inside. The router unwraps the frame, reads the packet, and wraps it again for the next hop.

## Who told the Pi all this? DHCP

You never typed an address into your Pi. When it joins the network, it sends a broadcast: "I am new here, can someone give me an address?" A **DHCP** server answers. At home it runs inside the router. DHCP stands for Dynamic Host Configuration Protocol.

| The Pi receives | Example | Used for |
|---|---|---|
| its own address and prefix | 192.168.1.50/24 | near-or-far decision |
| the default gateway | 192.168.1.1 | everything far away |
| a name server | 192.168.1.1 | turning names into addresses (module 11) |
| a time limit, the **lease** | often 12 or 24 hours | when to ask again |

On Raspberry Pi OS a service called NetworkManager does the asking. Its command is `nmcli`. Expected on the Pi, with your own values:

```text
$ nmcli -f IP4 device show eth0
IP4.ADDRESS[1]:                         192.168.1.50/24
IP4.GATEWAY:                            192.168.1.1
IP4.DNS[1]:                             192.168.1.1
```

Because an address is only on loan, it can change. Do not write your Pi's address into a program. This is also the reason why you log in to `sentinel.local`, a name, and not to a number.

## The trick at the door: NAT

The packet reaches your router with the sender `192.168.1.50`. If it left like that, the server could never answer, because countless homes contain a `192.168.1.50`.

So the router replaces the sender's address with its own public one. It notes the change in a table. When the answer arrives, it looks in the table, puts the private address back, and delivers. This is **NAT**, Network Address Translation.

> **Key term — Port (first look):** a number from 0 to 65535 next to the address that says which program on the machine is meant. We write it after a colon, or after a dot in tcpdump. Lesson 5 is about ports.

What if the Pi and the laptop both use port 40000 to talk to the same server? We tried it in the practice network, with a recorder on each side of the router. Inside:

```text
IP 192.168.1.50.40000 > 203.0.113.10.9001: UDP, length 11
IP 192.168.1.23.40000 > 203.0.113.10.9001: UDP, length 6
```

Outside:

```text
IP 198.51.100.7.40000 > 203.0.113.10.9001: UDP, length 11
IP 198.51.100.7.32149 > 203.0.113.10.9001: UDP, length 6
```

The server sees two visitors from one address, 198.51.100.7. Port 40000 was taken by the Pi, so the router gave the laptop's packet port 32149. The router's table now looks like this:

| Inside | Outside |
|---|---|
| 192.168.1.50:40000 | 198.51.100.7:40000 |
| 192.168.1.23:40000 | 198.51.100.7:32149 |

This has a consequence that shapes your whole project. An entry appears when a packet goes **out**. If a stranger sends a packet **in** and no entry matches, the router does not know who should get it, and throws it away.

> **Common mistake:** Planning a device that waits at home for a connection from the internet. Behind NAT nobody can reach it. The device must make the first move: it connects out, keeps the conversation open, and receives commands through it. Sentinel will work this way.

NAT is not a security system. It stops strangers by accident, and does nothing about bad software that is already inside. Do not switch on "port forwarding" in your router for this course. We never need it.

## See it in C++

Your program will want to know whether a router is known at all. The kernel shows its routes in `/proc/net/route`, with addresses in hex. These are its first four columns in the practice network:

```text
Iface   Destination  Gateway   Flags
eth0    00000000     0101A8C0  0003
eth0    0001A8C0     00000000  0001
```

Where is 192.168.1.1? It is `0101A8C0`, and it reads backwards. This is module 04's endianness again. The four bytes are in network order in memory: `C0 A8 01 01`. The kernel prints them as one 32-bit number, and on the Pi's little-endian processor the first byte in memory is the lowest byte of the number.

```cpp
// Finds the router (the "default gateway") the way the kernel knows it: /proc/net/route.
#include <charconv>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>

// "0101A8C0" -> 0x0101A8C0. The whole text must be hex digits, otherwise there is no answer.
std::optional<std::uint32_t> parse_hex(std::string_view text) {
  std::uint32_t value = 0;
  const char* const end = text.data() + text.size();
  const auto [stopped_at, error] = std::from_chars(text.data(), end, value, 16);
  if (error != std::errc{} || stopped_at != end) return std::nullopt;
  return value;
}

// The kernel stores an address in network byte order, then prints those four bytes as if they
// were one number on this little-endian CPU. So the FIRST part of the address is the LOWEST byte.
std::string address_text(std::uint32_t raw) {
  return std::to_string(raw & 0xFF) + '.' + std::to_string(raw >> 8 & 0xFF) + '.' +
         std::to_string(raw >> 16 & 0xFF) + '.' + std::to_string(raw >> 24);
}

int main() {
  std::ifstream table("/proc/net/route");
  std::string line;
  std::getline(table, line);   // the first line holds the column titles

  bool found = false;
  while (std::getline(table, line)) {
    std::istringstream columns(line);
    std::string interface, destination, gateway;
    columns >> interface >> destination >> gateway;

    if (destination != "00000000") continue;   // 0.0.0.0 here means "everything else"
    const auto raw = parse_hex(gateway);
    if (!raw) continue;
    std::cout << "everything else goes to " << address_text(*raw) << " through " << interface
              << "   (file says " << gateway << ")\n";
    found = true;
  }
  if (!found) std::cout << "no router known: only the local network is reachable\n";
}
```

The lines that matter:

- `std::istringstream` treats one line as a small input stream, and `>>` splits it at the spaces.
- A destination of `00000000` is the default route.
- `std::from_chars(…, 16)` turns hex text into a number; module 01 used it for decimal numbers. It returns a small struct with two members: where it stopped, and an error code. `const auto [stopped_at, error] = …` gives each member a name of its own. This is called a **structured binding**. Until now you wrote `result.ptr` and `result.ec` for the same two values. We accept the text only if all of it was used.
- `address_text` takes the lowest byte **first**. For an ordinary number, as in lesson 3, the first part is the highest byte. If you print an address and it comes out backwards, look here.

## Run it

```text
$ g++ -std=c++20 -Wall -Wextra -Wpedantic \
    m06-how-networks-work/demos/default_route.cpp -o /tmp/default_route
$ /tmp/default_route
everything else goes to 192.168.1.1 through eth0   (file says 0101A8C0)
```

> **Pi 4B limit:** The Pi has two ways out, `eth0` and `wlan0`. If both are connected, you see two default routes, and Linux prefers the cable. When the cable is pulled, the Wi-Fi route takes over. Your address changes at that moment, and open conversations break. A device program must be ready to connect again.

> **On the bench:** Run `default_route`, then `ping -c 3` to the address it prints, then `ping -c 3 1.1.1.1`, a public server that answers pings. If the first works and the second fails, the problem is beyond your router.

## Check yourself

1. The Pi sends a packet to 203.0.113.10. Whose MAC address does it look up with ARP?

<details><summary>Answer</summary>The router's. The server is not in the local network, so an ARP question about it would never be answered.</details>

2. On the Pi, `/proc/net/route` shows the gateway `FE01A8C0`. What address is it?

<details><summary>Answer</summary>Read the bytes from the back: C0, A8, 01, FE. That is 192.168.1.254.</details>

3. Your friend, at home on another network, tries to connect to 192.168.1.50 to reach your Pi. What happens?

<details><summary>Answer</summary>The packet never leaves your friend's home. The address is private, so it means a machine in their own network, if there is one.</details>

## Recap

- Far packets go in a frame to the default gateway. The packet inside keeps the server's address.
- DHCP lends the Pi its address, gateway and name server, so addresses can change.
- NAT lets many machines share one public address, and it means that a device must connect outwards.

The packet has reached the right machine. But dozens of programs run there. Which one gets the reading, and how does the sender know it arrived?
