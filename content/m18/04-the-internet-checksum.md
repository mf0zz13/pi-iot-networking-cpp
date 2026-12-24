# The checksum: did a bit fall over?

**Where we are.** Lessons 2 and 3 read every field of four headers and walked past the same one each time: the checksum. Reading it is easy. In this lesson you find out what it says, and how to compute it. You will need that in lesson 5, because a ping with a wrong checksum gets no answer.

## The shop receipt

A cashier types in ten prices and prints the total. At home you add up the ten prices again. If your total differs from the printed one, something is wrong with the receipt. You don't know what, but you will not trust it.

The internet checksum is such a total. The sender adds up all the numbers and writes down the result. The receiver adds again and compares.

> **Key term — checksum:** a small number computed from data and sent along with it. If the data changes on the way, the number usually does not fit any more.

## The arithmetic, exactly

IPv4, ICMP, UDP and TCP all use the same method:

1. Put 0 in the checksum field.
2. Read the data as 16-bit big-endian numbers and add them up. If one byte is left over at the end, pretend that a 0 follows it.
3. The sum needs more than 16 bits. Cut off what is above 16 bits and add it at the bottom. Repeat until nothing is above. This is called **folding**.
4. Flip all bits. That is the checksum.

```text
  sum    0003 5b90
         ^^^^ ^^^^
          |     |
          3 + 5b90 = 5b93     fold
                     a46c     flip all bits
```

Why flip at the end? It makes checking very cheap. Checksum and sum are now exact opposites: where one has a 1, the other has a 0. If the receiver adds up everything, **with** the checksum in its place, the result is `ffff`. Flipped, that is 0.

| Task | Checksum field contains | Result |
|---|---|---|
| create | 0 | the value to write into the field |
| check | what arrived | **0** if intact, anything else if damaged |

So one function does both jobs. In netkit it is called `internet_checksum`.

> **Common mistake:** Folding only once. `1ffff` folds to `10000`, which has 17 bits again. You need a loop. Most packets never show the difference, so the bug can hide for months.

What is covered? That differs:

| Checksum of | Covers |
|---|---|
| IPv4 | the header only, options included |
| ICMP | the whole ICMP message, header and data |
| UDP and TCP | header and data, plus the two IP addresses, the protocol and the length |

## See it in C++

`demos/checksum_steps.cpp` takes the IPv4 header from module 06. Its 20 bytes are already joined into ten numbers, so that you can follow with a pencil:

```cpp
// The checksum of an IPv4 header, one addition at a time, and what it does not notice.
#include <array>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <utility>

using Header = std::array<std::uint16_t, 10>;   // 20 bytes, already joined into 16-bit numbers

// Adds everything up. Whatever grows out of the top of 16 bits comes back in at the bottom.
std::uint32_t folded_sum(const Header& header, bool explain) {
  std::uint32_t sum = 0;
  for (const std::uint16_t number : header) {
    sum += number;
    if (explain) std::cout << "  + " << std::setw(4) << number << "  =  " << std::setw(5) << sum << "\n";
  }
  while (sum > 0xFFFF) {
    sum = (sum & 0xFFFF) + (sum >> 16);
    if (explain) std::cout << "  carry back  " << std::setw(4) << sum << "\n";
  }
  return sum;
}

std::uint16_t checksum(const Header& header) {
  return static_cast<std::uint16_t>(~folded_sum(header, false));
}

int main() {
  std::cout << std::hex << std::setfill('0');

  // The header from module 06, with 0 where the checksum belongs (the sixth number).
  Header header{0x4500, 0x003f, 0x9867, 0x4000, 0x4006, 0x0000, 0xc0a8, 0x0132, 0xcb00, 0x710a};
  std::cout << "create:\n";
  const std::uint32_t sum = folded_sum(header, true);
  header[5] = static_cast<std::uint16_t>(~sum);
  std::cout << "  flip all bits " << std::setw(4) << header[5] << "\n\n";

  std::cout << "check, intact:          " << std::setw(4) << checksum(header) << "\n";

  Header flipped = header;
  flipped[8] ^= 0x0100;   // one bit of the destination address
  std::cout << "check, one bit flipped: " << std::setw(4) << checksum(flipped) << "\n";

  Header swapped = header;
  std::swap(swapped[7], swapped[9]);   // half of the sender, half of the receiver
  std::cout << "check, two swapped:     " << std::setw(4) << checksum(swapped) << "\n";
}
```

The lines that matter:

- `sum` is a `std::uint32_t`. In a `std::uint16_t`, the carries would be lost at the top, and they belong into the result. For ten numbers 32 bits are plenty. For data of any size, take 64.
- `while (sum > 0xFFFF)` is the loop that folds. `sum & 0xFFFF` is the lower part, `sum >> 16` the part that sticks out.
- `~sum` flips all 32 bits. The cast keeps the lower 16.
- `flipped[8] ^= 0x0100` turns one single bit round. `^` is exclusive or, from module 04.

Our demo works on ready-made 16-bit numbers. Real data comes as bytes, sometimes in an odd number. In the lab you write that version.

## Run it

```text
pi@sentinel:~/course/code/build/m18 $ ./checksum_steps
create:
  + 4500  =  04500
  + 003f  =  0453f
  + 9867  =  0dda6
  + 4000  =  11da6
  + 4006  =  15dac
  + 0000  =  15dac
  + c0a8  =  21e54
  + 0132  =  21f86
  + cb00  =  2ea86
  + 710a  =  35b90
  carry back  5b93
  flip all bits a46c

check, intact:          0000
check, one bit flipped: 0100
check, two swapped:     0000
```

`a46c` is exactly what stands in the recorded header at bytes 10 and 11. In lesson 2 it appeared as the decimal number 42092.

## What it does not notice

Look at the last line. We swapped two numbers, half of the sender's address with half of the receiver's, and the check says "intact". A sum does not care about the order. Two errors that cancel each other out also go through.

And there is a more important limit. The checksum defends against accidents, not against people. Whoever changes a packet on purpose computes a new checksum. No secret is involved. If you want to know that nobody tampered with the data, you need the signatures and the TLS from module 16.

So why use it? Because it costs almost nothing, and because damage from cables and memory is rarely clever. Every router needs it too. A router subtracts 1 from the ttl, so the header changes and the checksum must change with it. You will do that in module 19.

## A wrong checksum that is no error

There is a surprise in the frame from module 06. Its IPv4 checksum is right. Its **TCP** checksum is wrong. The field contains `fe16`, and the correct value is `f8f5`. Yet the reading arrived.

The Pi's network hardware can compute TCP checksums faster than the processor. So the kernel leaves the job to it. It writes an unfinished value into the field and passes the frame on. A sniffer gets its copy at this moment, **before** the hardware has finished the job.

```text
 kernel ---> [copy for the sniffer] ---> hardware ---> cable
   fe16, unfinished                       f8f5, correct
```

> **Key term — checksum offload:** the network hardware computes or checks checksums in place of the processor.

The rule for reading captures: a bad TCP or UDP checksum on a packet that **your own machine sends** is normal. Our `describe_frame` in the lab therefore does not judge checksums. It only describes.

> **Pi 4B limit:** The Pi 4's Ethernet controller can take over this work, and that matters on a small processor: at Gigabit speed, more than 100 MB per second would have to be added up. You can ask the driver: `ethtool -k eth0 | grep checksumming` (package `ethtool`). Lines ending in `on` name what the hardware does.

> **On the bench:** Record one outgoing TCP packet with `sudo tcpdump -n -v -c 1 -i eth0 'src host YOUR-PI and tcp'`, where YOUR-PI is the Pi's address. The `-v` stands for "verbose": tcpdump prints more fields, and it recomputes the checksums. If it says `incorrect` for your own packets, you have caught the offload in the act. Change `src` to `dst`, and the packets that arrive are correct.

## Check yourself

1. The data is the four bytes `00 01 f0 0f`. What is the checksum?

<details><summary>Answer</summary>0x0001 + 0xf00f = 0xf010. Nothing to fold. All bits flipped: 0x0fef.</details>

2. You compute the checksum over a received header, field included, and get 0. What do you know?

<details><summary>Answer</summary>That no simple damage happened. You do not know that nobody changed it on purpose, and a swap of two 16-bit numbers would go unnoticed.</details>

3. You build a packet, compute the checksum, and afterwards change the sequence number. What happens?

<details><summary>Answer</summary>The checksum no longer fits, and the receiver throws the packet away without a word. Compute the checksum last.</details>

## Recap

- Add 16-bit numbers, fold the carries until none is left, flip all bits.
- Create with 0 in the field. Check with everything in place, and expect 0.
- It finds accidents, not attackers. In your own outgoing TCP packets it may look wrong, because the hardware completes it.

Now you can read all the headers and seal a message of your own. Time to send one.
