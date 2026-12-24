# IP addresses and subnets: near or far?

**Where we are.** In lesson 2 the Pi found the laptop's MAC address by asking the whole local network. That works only for machines on that network. So before the Pi sends anything, it must decide whether the target is near or far. This lesson shows how it decides, using the masks and shifts from module 04.

## Street and house number

A MAC address says who made the hardware. It says nothing about where the machine is, just as a person's name does not tell you their street. For a journey across the world you need an address with a place in it.

> **Key term — IPv4 address:** 32 bits that say where a machine is connected. We write them as four decimal numbers of 0 to 255 with dots between them: `192.168.1.50`. Each number is one byte.

The front part of the address is the **network**, like a street. The rest is the **host**, like a house number. All machines in one local network have the same front part. A **host** is any machine with an address: your Pi, a laptop, a server.

Where does the front part end? You cannot see it in the address alone. A second number says it.

> **Key term — Prefix length and CIDR:** `192.168.1.50/24` means "the first 24 bits are the network". This way of writing is called **CIDR** notation. A block of addresses with the same prefix, such as `192.168.1.0/24`, is a **subnet**.

## The decision is one AND

From the prefix length you build a **mask**: ones for the network bits, zeros for the host bits. For /24 that is 24 ones and 8 zeros, `0xFFFFFF00`. Older tools write the same mask as `255.255.255.0`.

```text
 Pi       11000000 10101000 00000001 00110010
 mask     11111111 11111111 11111111 00000000
          ----------------------------------- AND
 network  11000000 10101000 00000001 00000000
          = 192.168.1.0
```

AND keeps the network bits and turns the host bits into 0. Do it with your own address, do it with the target, and compare. Equal means near: ask with ARP and deliver directly. Different means far: give it to the router. Every machine makes this decision for every packet.

## Special addresses in a subnet

| Host bits | In 192.168.1.0/24 | Meaning |
|---|---|---|
| all 0 | 192.168.1.0 | the network itself |
| all 1 | 192.168.1.255 | the **broadcast address**: everyone in this subnet |
| anything else | .1 to .254 | hosts |

A /24 has 8 host bits, so 2⁸ = 256 addresses. Two are special, and 254 are left for hosts. In general there are `2^(32 − prefix)` addresses, and usually 2 fewer for hosts.

To compute the broadcast address, switch all host bits **on**: `network | ~mask`. The `~` turns the mask round, so its ones are now on the host bits.

Three prefixes break the pattern:

| Prefix | Addresses | Usable | Why |
|---|---|---|---|
| /32 | 1 | 1 | names exactly one machine |
| /31 | 2 | 2 | a link between two machines; there is no "everyone else" to call |
| /0 | 2³² | 2³² − 2 | every address there is |

A longer prefix means a **smaller** network. /24 has 254 hosts, /16 has 65,534.

> **Common mistake:** Building the mask with `~0u << (32 - prefix)` and forgetting /0. The shift is then 32, on a type with 32 bits. C++ calls that **undefined behaviour**: the language promises no result at all, on any processor. We compiled that line with GCC for the Pi's processor. With the prefix known only at run time, the mask came out as all ones instead of all zeros. With a constant 0 in the code and `-O2`, it came out as all zeros, which looks right. So one good test run proves nothing. Handle /0 as a separate case. The same problem hits `1u << 32` when you count the addresses of a /0; count in 64 bits.

## Private addresses

Three ranges are reserved for private use. Nobody owns them, and routers on the internet do not carry them:

| Range | Often seen in |
|---|---|
| 10.0.0.0/8 | companies, some home routers |
| 172.16.0.0/12 | companies, virtual machines |
| 192.168.0.0/16 | most homes |

Millions of homes use `192.168.1.50` at the same time. That is fine inside each home. It becomes a problem when a packet leaves, and lesson 4 shows the trick that solves it. The range 127.0.0.0/8 is different: `127.0.0.1` always means "this machine itself", through the `lo` interface.

There is also IPv6, with 128-bit addresses. The layers and ideas stay the same. We compute with IPv4 because its numbers fit in a `std::uint32_t` and in your head.

## See it in C++

```cpp
// The question every machine asks before it sends: is that address on my own network?
#include <bitset>
#include <cstdint>
#include <iostream>
#include <string>

// Four numbers become one 32-bit number. The first one is the most significant.
std::uint32_t make_address(std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t d) {
  return a << 24 | b << 16 | c << 8 | d;
}

std::string bits(std::uint32_t value) {
  std::string text = std::bitset<32>(value).to_string();
  for (std::size_t position : {24u, 16u, 8u}) text.insert(position, " ");
  return text;
}

void decide(const std::string& name, std::uint32_t mine, std::uint32_t target, std::uint32_t mask) {
  const bool same = (mine & mask) == (target & mask);
  std::cout << name << "\n  target " << bits(target) << "\n  & mask " << bits(target & mask) << "\n  -> "
            << (same ? "same network: deliver directly" : "other network: give it to the router") << "\n";
}

int main() {
  const std::uint32_t pi = make_address(192, 168, 1, 50);
  const std::uint32_t mask = 0xFFFFFF00;   // /24: 24 ones, then 8 zeros

  std::cout << "Pi       " << bits(pi) << "\nmask     " << bits(mask) << "\nnetwork  " << bits(pi & mask)
            << "\n\n";
  decide("laptop 192.168.1.23", pi, make_address(192, 168, 1, 23), mask);
  decide("server 203.0.113.10", pi, make_address(203, 0, 113, 10), mask);
}
```

The lines that matter:

- `make_address` shifts each part to its place, exactly as you built big-endian numbers in module 04. The result is an ordinary number, so `10.0.0.9 < 10.0.0.10` is a plain comparison. As text, the order would be wrong.
- `(mine & mask) == (target & mask)` is the whole decision. The brackets are needed: in C++, `==` binds tighter than `&`.
- `std::bitset<32>` is here only to print the bits.

## Run it

```text
$ g++ -std=c++20 -Wall -Wextra -Wpedantic \
    m06-how-networks-work/demos/same_network.cpp -o /tmp/same_network
$ /tmp/same_network
Pi       11000000 10101000 00000001 00110010
mask     11111111 11111111 11111111 00000000
network  11000000 10101000 00000001 00000000

laptop 192.168.1.23
  target 11000000 10101000 00000001 00010111
  & mask 11000000 10101000 00000001 00000000
  -> same network: deliver directly
server 203.0.113.10
  target 11001011 00000000 01110001 00001010
  & mask 11001011 00000000 01110001 00000000
  -> other network: give it to the router
```

Now find the real thing. In the practice network, and with your own numbers on the Pi:

```text
$ ip -br addr
lo               UNKNOWN        127.0.0.1/8
wlan0            DOWN
eth0@if5         UP             192.168.1.50/24
```

The `@if5` marks a software cable; your Pi prints plain `eth0`. You may also see long IPv6 addresses that contain colons.

> **On the bench:** Run `ip -br addr` on your Pi and write down its address and prefix. Change the numbers in `same_network.cpp` to yours, and test it with your laptop's address and with `1.1.1.1`.

## Reading an address strictly

In the lab you turn text into an address. It looks easy, and that is why it goes wrong. You read a number digit by digit: multiply what you have by 10 and add the new digit.

| Next character | Value | Decision |
|---|---|---|
| `1` | 1 | go on |
| `6` | 16 | go on |
| `8` | 168 | go on |
| `.` | 168 | not a digit: the number ends here |

Check the limit after **every** digit. If you wait until the end, a long enough number overflows 32 bits, starts again from 0, and can look harmless: `4294967297` becomes 1.

`std::string_view` helps you to move along the text without copying it:

```cpp
std::string_view text = "eth0:up";
text.starts_with("eth0");   // true
text.remove_prefix(5);      // text is now "up"; the characters themselves are untouched
```

One rule surprises people. Refuse a number with a leading zero, such as `010`. Some programs read it as octal, a number system with base 8. Look at what `ping` makes of it:

```text
$ ping -c 1 010.0.0.1
PING 010.0.0.1 (8.0.0.1) 56(84) bytes of data.
```

You typed 10 and it went to 8. If a security check reads the address one way and the program that connects reads it the other way, an attacker can walk between them. A strict parser has no such gap.

## Check yourself

1. Your Pi is `192.168.1.50/24`. Is `192.168.10.50` near or far?

<details><summary>Answer</summary>Far. The first three bytes must match, and 1 is not 10. The packet goes to the router.</details>

2. A subnet is `10.20.16.0/20`. How many host bits does it have, and what is its broadcast address?

<details><summary>Answer</summary>32 − 20 = 12 host bits. Switching them all on gives 10.20.31.255: the low 4 bits of the third byte turn 16 into 31, and the last byte becomes 255.</details>

3. Why does a /31 have two usable addresses and not zero?

<details><summary>Answer</summary>It is meant for a link between two machines. With one partner there is no need for a broadcast address, so both addresses are given to hosts.</details>

## Recap

- An IPv4 address is a 32-bit number. The prefix length says how many of its bits are the network.
- `(a & mask) == (b & mask)` decides between "deliver directly" and "give it to the router".
- The edges need care: /0, /31, /32, leading zeros and overflow.

The laptop was near. The server is far, so the reading now goes to the router, and the router changes it on the way out.
