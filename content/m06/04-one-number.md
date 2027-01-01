# An address is one number

**Where we are.** In lesson 3 the Pi could ask everybody in its own network. Before it asks, it has to decide whether an address belongs to that network, and it does so for every single packet. That takes one calculation. Text such as `192.168.1.50` is useless for calculating. This lesson shows what stands behind the dots.

## Hours, minutes, seconds

"2:30:15" is a way to write a length of time. Whoever wants to compare two such times turns them into seconds first: one number each. The colons are for people.

The dots in an IP address are for people too.

> **Key term — IPv4 address:** a number of 32 bits that names one interface in the internet layer. We write its four bytes in decimal, with dots between them: `192.168.1.50`.

```text
   192   .   168   .    1    .   50
  0xc0      0xa8      0x01      0x32

  = 0xc0a80132  =  3232235826
```

The first part is the most significant one, as in every number that you write. It is the "shift up, then join" of module 04, with four bytes in place of two.

Each part is one byte. So it can't be larger than 255, and `192.168.1.300` is no address.

## What you gain

| You want to | With text | With a number |
|---|---|---|
| compare two addresses | works, if both are written the same way | `==` |
| sort a list | wrong: `10.0.0.10` comes before `10.0.0.9` | `<` |
| get the next address | cut, count, join, mind the 255 | `+ 1` |
| ask "is it in my network?" | hopeless | one `&` (lesson 6) |

## Back to text

To print an address, take the bytes out again. Shift the one you want down to the bottom, and cut off everything above it:

```text
 value                0xc0a80132
 value >> 16          0x0000c0a8     moved down by two bytes
 value >> 16 & 0xff   0x000000a8     = 168, the second part
```

Shift by 24, 16, 8 and 0, and you have all four parts. `>>` binds tighter than `&`, so this needs no brackets.

## See it in C++

`demos/one_number.cpp` joins the four parts, and shows where text and number disagree:

```cpp
// Four numbers with dots between them are only a way of writing one number of 32 bits.
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <string>

// The first part is the most significant one, as in every number that people write.
std::uint32_t join(std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t d) {
  return a << 24 | b << 16 | c << 8 | d;
}

void show(const std::string& text, std::uint32_t value) {
  std::cout << std::left << std::setw(15) << text << std::right << "0x" << std::hex << std::setfill('0')
            << std::setw(8) << value << std::dec << std::setfill(' ') << std::setw(12) << value << "\n";
}

int main() {
  const std::uint32_t pi = join(192, 168, 1, 50);
  show("192.168.1.50", pi);
  show("192.168.1.51", pi + 1);
  show("127.0.0.1", join(127, 0, 0, 1));

  // Which address comes first in a sorted list? Text and number disagree.
  const std::string nine = "10.0.0.9", ten = "10.0.0.10";
  std::cout << std::boolalpha << "as text,    " << nine << " < " << ten << ": " << (nine < ten) << "\n"
            << "as numbers, " << nine << " < " << ten << ": " << (join(10, 0, 0, 9) < join(10, 0, 0, 10))
            << "\n";
}
```

- `join` takes `std::uint32_t` and not `std::uint8_t`. A small type would become an `int` before the shift (module 04, lesson 4), and `192 << 24` doesn't fit into an `int`.
- `pi + 1` is the neighbour's address. No text gets cut.
- In a `std::string`, `<` compares character by character. `9` is larger than `1`, and there the comparison ends. It never notices that one number has two digits.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m06/one_number
192.168.1.50   0xc0a80132  3232235826
192.168.1.51   0xc0a80133  3232235827
127.0.0.1      0x7f000001  2130706433
as text,    10.0.0.9 < 10.0.0.10: false
as numbers, 10.0.0.9 < 10.0.0.10: true
```

Read the hex column in pairs of digits: `c0`, `a8`, `01`, `32`. Those are the four parts. In decimal you can't see them any more. So if you ever print an address while hunting a bug, print it in hex.

`127.0.0.1` deserves a place in your memory. It means "this machine itself", on every computer in the world, and it goes through the `lo` interface from lesson 2. A packet to it never leaves the Pi.

## In which order do the bytes lie?

In module 04 you learned that the Pi stores the least significant byte first, and that networks send the most significant one first. Does that matter here?

Not as long as you calculate. `0xc0a80132` is a value, and `>>` and `&` work with values, whichever way they lie in memory. This is called **host order**: an ordinary number of this computer. Before the address goes out to the network, somebody has to put its bytes in network order. For a packet, your `ByteWriter::u32` does that.

> **Common mistake:** Turning the bytes round "to be safe". Then `192.168.1.50` becomes `50.1.168.192`, and all comparisons are wrong while every single call succeeds. In our library the rule is: the number that you calculate with is in host order. In the lab it is called `value`, in the type `Ipv4Addr`. Bytes that lie ready for the network are in network order: those in a packet, and those in the form that your program hands to the kernel in module 07. Convert once, when the number goes from one side to the other. In lesson 8 you meet a file of the kernel that does it differently, and that is where the confusion usually begins.

> **Pi 4B limit:** The Pi's processor has 64-bit registers, so 32 bits are half of one. Comparing two addresses takes one instruction, and comparing two texts takes a loop. For one packet nobody cares. When your Pi becomes a router in module 19, it decides this for every packet that passes.

And IPv6? Its addresses have 128 bits and are written in hex, with colons. The layers and the ideas stay the same. We calculate with IPv4, because its numbers fit into a `std::uint32_t`, and into your head.

> **On the bench:** `ip -br addr` shows your interfaces with their addresses, one per line. Turn your Pi's IPv4 address into hex with the pencil, part by part. Then put it into `join` in `m06-how-networks-work/demos/one_number.cpp`, run `cmake --build build/m06`, and compare.

## Check yourself

1. Which address is `0x0a000001`?

<details><summary>Answer</summary><code>0a</code>, <code>00</code>, <code>00</code>, <code>01</code>: 10.0.0.1.</details>

2. What do you get from `value >> 24` for `192.168.1.50`, and why does it need no mask?

<details><summary>Answer</summary>192. After a shift by 24 only the highest byte is left, and zeros stand above it. There is nothing to cut off.</details>

3. What comes after `10.0.0.255` if you add 1?

<details><summary>Answer</summary>10.0.1.0. The last byte is full, and the carry goes into the next one, as in every number.</details>

## Recap

- An IPv4 address is one number of 32 bits. The dots are for people.
- Join with `<<` and `|`, take apart with `>>` and `&`. The first part is on top.
- The number you calculate with is in host order, and the bytes for the network are in network order. Print addresses in hex when you hunt a bug.

People will go on typing text, though. Turning it into this number sounds like the easy part, and it is where the security holes are.
