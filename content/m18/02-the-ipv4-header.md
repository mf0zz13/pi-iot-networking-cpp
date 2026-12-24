# The IPv4 header, bit by bit

**Where we are.** Lesson 1 delivered whole frames, and you can read their first 14 bytes. In module 06 the next step was `(frame.u8() & 0x0F) * 4`, to jump over the IPv4 header. Today we do not jump. We read the same frame from module 06, field by field, and then ask what happens if a field lies.

## A parcel label with fixed boxes

The label on a parcel has boxes in fixed places: from, to, weight, "fragile". The machine in the sorting centre does not search for the word "to". It looks at the place where that box always is.

An IPv4 header is such a label. No field has a name in it, and there are no separators. The position is the meaning. So all you need is a table of positions and a `ByteReader`.

## The 20 bytes, exactly

```text
 byte  0         1         2                   3
      +---------+---------+-------------------+
   0  | ver|len | priority|   total length    |
      +---------+---------+-------------------+
   4  |        id         | flags |  offset   |
      +---------+---------+-------------------+
   8  |   ttl   | protocol|     checksum      |
      +---------+---------+-------------------+
  12  |         from: IPv4 address            |
      +---------------------------------------+
  16  |         to: IPv4 address              |
      +---------------------------------------+
  20  |  options (rare), then the payload     |
```

| Byte | Field | Meaning |
|---|---|---|
| 0, high 4 bits | version | always 4 |
| 0, low 4 bits | header length | in units of 4 bytes; 5 means 20 bytes. Also called IHL |
| 1 | priority | usually 0. Older name: type of service, `tos` |
| 2–3 | total length | header **plus** payload, in bytes |
| 4–5 | id | the pieces of one fragmented packet share it |
| 6–7 | flags and offset | `0x4000` don't fragment, `0x2000` more fragments follow, low 13 bits: offset in units of **8** bytes |
| 8 | ttl | "time to live": how many more routers may pass the packet on. Each one subtracts 1 |
| 9 | protocol | what is inside: 1 ICMP, 6 TCP, 17 UDP |
| 10–11 | checksum | protects this header; lesson 4 |
| 12–15 | from | sender |
| 16–19 | to | receiver |

Note the order, because it is the other way round from Ethernet. Ethernet writes destination, then source. IPv4 writes source, then destination.

Two fields count in units that are not bytes. The header length has only 4 bits, which reach 15. In units of 4 bytes, that gives headers of up to 60 bytes. The offset has 13 bits, which reach 8191. In units of 8 bytes, that covers a packet of 64 KiB. Forgetting one of these factors is an easy bug, because small packets keep working.

> **Key term — options:** extra bytes between byte 20 and the payload. They are rare today, but legal. A parser that assumes 20 bytes reads options as payload.

## Fragments

In module 10 you saw that a large packet is cut into pieces. Now you can see how the receiver puts them together. A ping with 3000 data bytes made three packets with the same id:

| Piece | more fragments | offset field | offset in bytes |
|---|---|---|---|
| first | yes | 0 | 0 |
| second | yes | 185 | 1480 |
| last | no | 370 | 2960 |

Only the first piece contains the header of the next layer. In the second piece, the bytes after the IPv4 header come from the middle of the data. If you read them as port numbers, you get numbers, but they mean nothing. So the rule is: **a packet is a fragment if "more fragments" is set or if the offset is not 0**, and we do not look inside fragments.

## See it in C++

`demos/read_ip_header.cpp` contains the first 34 bytes of the frame from module 06, lesson 1:

```cpp
// Module 06 skipped over these 20 bytes. Here is every field of them, and one lie.
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <string>

#include "nk/bytes.hpp"
#include "nk/ipv4.hpp"

// The first 34 bytes of the frame from module 06: Ethernet header, then IPv4 header.
const nk::Bytes captured{
    0x3c, 0x84, 0x6a, 0x10, 0x22, 0x01, 0xdc, 0xa6, 0x32, 0x4b, 0x07, 0x1e, 0x08, 0x00,
    0x45, 0x00, 0x00, 0x3f, 0x98, 0x67, 0x40, 0x00, 0x40, 0x06,
    0xa4, 0x6c, 0xc0, 0xa8, 0x01, 0x32, 0xcb, 0x00, 0x71, 0x0a};

void show(const std::string& name, const std::string& value) {
  std::cout << "  " << std::left << std::setw(16) << name << value << "\n";
}

int main() {
  try {
    nk::ByteReader in(captured);
    in.bytes(12);   // two MAC addresses, seen in lesson 1
    std::cout << std::hex << "ether type 0x" << in.u16() << std::dec << "\n";

    const std::uint8_t first = in.u8();   // two values share this byte
    const std::size_t header_length = (first & 0x0F) * std::size_t{4};
    show("version", std::to_string(first >> 4));
    show("header length", std::to_string(header_length));
    show("priority", std::to_string(in.u8()));
    const std::size_t total_length = in.u16();
    show("total length", std::to_string(total_length));
    show("id", std::to_string(in.u16()));

    const std::uint16_t fragment = in.u16();   // three flag bits, then 13 bits of offset
    show("don't fragment", (fragment & 0x4000) != 0 ? "yes" : "no");
    show("more fragments", (fragment & 0x2000) != 0 ? "yes" : "no");
    show("offset", std::to_string((fragment & 0x1FFF) * 8));

    show("ttl", std::to_string(in.u8()));
    show("protocol", std::to_string(in.u8()));
    show("checksum", std::to_string(in.u16()));
    show("from", nk::Ipv4Addr{in.u32()}.to_string());
    show("to", nk::Ipv4Addr{in.u32()}.to_string());

    std::cout << "payload: " << total_length - header_length << " bytes\n";

    const std::size_t lie = 16;   // what if the sender had written this as total length?
    std::cout << "payload if total length says 16: " << lie - header_length << " bytes\n";
  } catch (const nk::ParseError& error) {
    std::cerr << "damaged frame: " << error.what() << "\n";
    return 1;
  }
}
```

The lines that matter:

- `first >> 4` and `first & 0x0F` take the two halves of one byte apart. The byte is `0x45`: version 4, five units.
- `fragment & 0x4000` tests one bit. `fragment & 0x1FFF` keeps the low 13 bits. Then the factor 8 turns units into bytes.
- `nk::Ipv4Addr{in.u32()}` uses your class from module 06. `u32()` returns the number in host order, and that is what `Ipv4Addr` stores.
- `std::to_string(in.u8())` prints a number. `std::cout << in.u8()` would print a character.

## Run it

```text
pi@sentinel:~/course/code/build/m18 $ ./read_ip_header
ether type 0x800
  version         4
  header length   20
  priority        0
  total length    63
  id              39015
  don't fragment  yes
  more fragments  no
  offset          0
  ttl             64
  protocol        6
  checksum        42092
  from            192.168.1.50
  to              203.0.113.10
payload: 43 bytes
payload if total length says 16: 18446744073709551612 bytes
```

There is module 06's picture again: 20 bytes of header, 43 bytes inside, and TCP as the next envelope, because the protocol is 6.

Now look at the last line.

## Lengths that lie

A length in a packet is a claim by a stranger. Here a sender claims a total length of 16, although the header alone has 20. The subtraction 16 − 20 has no negative result in `std::size_t`. It wraps round to a number with twenty digits. Use that as a size, and your program reads far outside its buffer.

So a parser checks each claim **before** it calculates with it. For IPv4 there are four:

| Claim | Must hold | Otherwise |
|---|---|---|
| version | is 4 | this is not IPv4 at all |
| header length | at least 5 units | shorter than its own fixed fields |
| header length | that many bytes exist | the options are missing |
| total length | not smaller than the header, not larger than what we hold | the payload would be negative, or cut short |

If a check fails, throw `ParseError`, the course's signal for "bad data from outside" since module 04. The caller drops this one packet and goes on with the next.

`ByteReader` helps you: skipping the options with `in.bytes(…)` throws by itself if they are not there. The wrap-around it cannot see, because that happens in your own arithmetic.

## When the frame is longer than the packet

There is one honest case where the numbers do not match. An Ethernet frame must have at least 60 bytes. A short packet, such as a TCP acknowledgement without data, fills only 54. The sender's network hardware then adds zeros at the end.

```text
 |<-- 14 -->|<------- total length: 40 ------>|<- 6 ->|
 +----------+----------------+----------------+-------+
 | Ethernet | IPv4 header 20 | TCP header 20  | zeros |
 +----------+----------------+----------------+-------+
```

These zeros are called **padding**. They are not data. If you count "everything up to the end of the frame" as payload, you report 6 bytes that nobody sent. The end of a packet is where the **total length** says it is, not where the frame ends. So "larger than what we hold" is an error, and "smaller than what we hold" is normal.

> **Common mistake:** Testing only on one machine. On `lo`, and between programs on the same Pi, there is no Ethernet hardware and no padding. The bug appears with the first real cable.

> **Pi 4B limit:** The Pi's processor is little-endian, and the header is big-endian. You could put a C struct over these bytes and it would compile. Every number above 255 would be wrong, and the two halves of byte 0 would be swapped as well. `ByteReader` gives the same answer on every processor.

> **On the bench:** `sudo tcpdump -n -x -c 1 -i eth0 icmp` prints one packet as hex, starting at the IPv4 header. Ping the Pi, then decode the 20 bytes with the table and a pencil. Check your answer with `-v` in place of `-x`.

## Check yourself

1. A packet begins with `46 00 00 1e`. How long are the header and the payload?

<details><summary>Answer</summary>The header is 6 × 4 = 24 bytes. The total length is 0x1e = 30, so the payload has 6 bytes.</details>

2. Bytes 6 and 7 are `20 b9`. What do they say?

<details><summary>Answer</summary>0x2000 is set: more fragments follow. The low 13 bits are 0xb9 = 185, so this piece starts at byte 1480. It is a fragment, and not the first one.</details>

3. A frame of 60 bytes contains a packet with total length 31. Is the frame damaged?

<details><summary>Answer</summary>No. 14 + 31 = 45 bytes are real, and the other 15 are padding.</details>

## Recap

- In a header, the position is the meaning. IPv4 has 20 fixed bytes, and options may follow.
- Header length counts in 4s, the fragment offset in 8s, and the total length includes the header.
- Every length is a claim. Check it before you subtract.

The protocol field said 6, so a TCP header comes next. The other two answers, 17 and 1, lead to UDP and ICMP.
