# Near or far?

**Where we are.** The Pi can ask its own network for a MAC address (lesson 3), and an address is a number (lesson 4). For the server in another country, asking the room is pointless: nobody there would answer. So before every packet the Pi decides: is this address in my room, or outside? This lesson shows how it decides, with a single `&`.

## Street and house number

"Mill Lane 23" has two parts. If you live in Mill Lane yourself, you walk over. For any other street you take the letter to the post office. You don't need a map of the town for that. You only compare the name of the street.

An IP address has the same two parts. The front part names the **network**, and the rest names the **host**. A host is any machine with an address: your Pi, a laptop, a server. All machines in one local network have the same front part.

Only: where does the front part end? You can't see that in the address. A second number says it.

> **Key term — prefix length:** the number of bits that belong to the network, counted from the left. `192.168.1.50/24` means: the first 24 bits are the street, the other 8 are the house number. This spelling with the slash is called **CIDR**.

> **Key term — subnet:** all addresses with the same network bits, such as `192.168.1.0/24`. All host bits are 0 in this spelling.

## The decision is one AND

From the prefix length you build a **mask**: ones over the network bits, zeros over the host bits. For /24 that is `0xffffff00`. Many tools write the same mask as `255.255.255.0`.

`&` keeps the bits under the ones, and turns all others into 0 (module 04, lesson 2):

```text
 Pi       11000000 10101000 00000001 00110010
 mask     11111111 11111111 11111111 00000000
          ----------------------------------- AND
 network  11000000 10101000 00000001 00000000
          = 192.168.1.0
```

Do that with your own address. Do it with the target. Compare.

- **Equal: near.** Ask the room with ARP, and send the frame to the target itself.
- **Different: far.** Give the packet to the router.

Every machine does this for every packet that it sends.

## See it in C++

`demos/same_network.cpp` asks the question in two networks, for two targets each, and prints the bits:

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

void show_mine(std::uint32_t mine, std::uint32_t mask) {
  std::cout << "Pi       " << bits(mine) << "\nmask     " << bits(mask) << "\nnetwork  " << bits(mine & mask)
            << "\n\n";
}

int main() {
  const std::uint32_t at_home = make_address(192, 168, 1, 50);
  const std::uint32_t mask_24 = 0xFFFFFF00;   // /24: 24 ones, then 8 zeros
  show_mine(at_home, mask_24);
  decide("laptop 192.168.1.23", at_home, make_address(192, 168, 1, 23), mask_24);
  decide("server 203.0.113.10", at_home, make_address(203, 0, 113, 10), mask_24);

  const std::uint32_t at_work = make_address(10, 20, 16, 5);
  const std::uint32_t mask_20 = 0xFFFFF000;   // /20: 20 ones, then 12 zeros
  std::cout << "\n";
  show_mine(at_work, mask_20);
  decide("printer 10.20.31.9", at_work, make_address(10, 20, 31, 9), mask_20);
  decide("camera 10.20.32.9", at_work, make_address(10, 20, 32, 9), mask_20);
}
```

- `(mine & mask) == (target & mask)` is the whole decision. The brackets are needed: in C++, `==` binds tighter than `&`. Without them you compare first and mask afterwards. The compiler warns about it with `-Wall`.
- `std::bitset<32>`, from `<bitset>`, is here only to print a number in binary.
- `text.insert(position, " ")` puts a space in. The loop goes from the back to the front, so that the first space doesn't move the places of the others.

## Run it

This is the first half of the output. The second half comes in the next section:

```text
pi@sentinel:~/course/code $ ./build/m06/same_network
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

Your Pi's address and prefix stand in one line of `ip -br addr` (`-br` for "brief"). In the practice network:

```text
$ ip -br addr
lo               UNKNOWN        127.0.0.1/8
eth0@if3         UP             192.168.1.50/24
```

The `@if3` belongs to the software cable of the practice network. Your Pi prints plain `eth0` or `wlan0`, and probably some long IPv6 addresses with colons.

## A prefix that doesn't end at a dot

/8, /16 and /24 end exactly at a dot, so you can do them by eye. Others end in the middle of a byte. Take `10.20.16.5/20`:

```text
 address  00001010 00010100 0001|0000 00000101
 mask     11111111 11111111 1111|0000 00000000
 network  00001010 00010100 0001|0000 00000000
          = 10.20.16.0
```

Is `10.20.31.9` in the same network? 31 is `0001 1111`. Its upper four bits are `0001`, the same. So it is near, although the third number is a different one. `10.20.32.9` is far: 32 is `0010 0000`.

The second half of the run does this calculation, with a printer and a camera at these two addresses:

```text
Pi       00001010 00010100 00010000 00000101
mask     11111111 11111111 11110000 00000000
network  00001010 00010100 00010000 00000000

printer 10.20.31.9
  target 00001010 00010100 00011111 00001001
  & mask 00001010 00010100 00010000 00000000
  -> same network: deliver directly
camera 10.20.32.9
  target 00001010 00010100 00100000 00001001
  & mask 00001010 00010100 00100000 00000000
  -> other network: give it to the router
```

Whoever only compares the first three numbers gets the printer wrong.

**On paper.** Your Pi is `192.168.1.50/24`. Is `192.168.10.50` near or far? And with /16? Decide first, then check yourself with the picture. The answer is in question 1, too.

```visual
file: slide-the-prefix.html
caption: Choose a target, then move the prefix length. Where does near become far?
text: Three rows of 32 bits stand below each other: the Pi's address 192.168.1.50, the mask, and a target. You choose the target and move the prefix length from /8 to /30. A vertical line shows how many bits belong to the network. Only the bits left of it are compared, and those that differ are marked. The picture also shows both networks after the AND, and the result.
  Target 192.168.1.23: with /24 both networks are 192.168.1.0, so it is near. That stays so up to /26. From /27 on it is far, because bit 27 is different.
  Target 192.168.10.50: with /24 it is far, because the networks are 192.168.1.0 and 192.168.10.0. With /16 both are 192.168.0.0, and it is near. The change comes between /20 and /21, in the middle of the third number, because bit 21 is the first one that differs.
  Target 203.0.113.10: far with every prefix in the picture, because the difference begins at bit 5, in the first number.
  Neither address changes in all this. A longer prefix compares more bits, so fewer addresses are near.
```

> **Common mistake:** Deciding by eye, "the first three numbers are equal". That is right for /24 only. If the prefix in your own network is another one, the rule of thumb is wrong, and the calculation isn't.

> **Pi 4B limit:** With cable *and* Wi-Fi in the same home network, the Pi has two addresses in the same subnet. Then "near" is true for both interfaces, and the network bits can't decide which one to use. Linux takes the one with the lower **metric**, a number for "how much I dislike this way". Lesson 9 comes back to it.

> **On the bench:** Run `ip -br addr`, and write down your Pi's address and prefix. Change the first network in `main` to your own. Four things belong together: your address in `at_home`, the mask, the two targets (your laptop, and `1.1.1.1`), and the names in quotes. The program wants the whole mask, and not the prefix: /24 is `0xFFFFFF00`, and for another prefix you write down its ones and turn them into hex. Decide on paper first, then build and run it.

## Check yourself

1. Your Pi is `192.168.1.50/24`. Is `192.168.10.50` near or far? What if the prefix were /16?

<details><summary>Answer</summary>Far with /24: the third byte belongs to the network, and 1 isn't 10. With /16 only 192.168 counts, and it would be near.</details>

2. What does the network `10.20.16.0/20` look like as a mask in hex?

<details><summary>Answer</summary>20 ones and 12 zeros: <code>0xfffff000</code>. Four bits are one hex digit, so five digits are <code>f</code>.</details>

3. Somebody gives the Pi the prefix /16 by mistake; the real network is /24. It wants to reach `192.168.10.50`, which stands in another building. What happens?

<details><summary>Answer</summary>The Pi takes it for near and asks with ARP. Nobody in the room answers, so <code>ping</code> says "Destination Host Unreachable", with the Pi's own address in front, as in lesson 3. The router could have helped, but it was never asked.</details>

## Recap

- The prefix length says how many bits are the network. The mask has ones there.
- `(a & mask) == (b & mask)`: equal is near, different is far.
- Prefixes may end in the middle of a byte. Calculate, don't guess by eye.

For most prefixes the mask is easy to build. At the edges, C++ sets a trap that a good test run doesn't show.
