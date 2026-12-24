# Inside the packet: TCP, UDP and ICMP

**Where we are.** Lesson 2 ended at the protocol field. It holds a number that says which header comes next. You have used TCP since module 07 and UDP since module 10, always through a socket. Now you see what the kernel wrote for you each time.

## One counter, three forms

At a post office counter there are different forms for different services. The registered letter needs a long form with a serial number and a receipt. The postcard needs almost nothing. The third form is for the staff themselves: "this address does not exist".

Those are TCP, UDP and ICMP. The length of each form shows how much the service promises.

## UDP: eight bytes

```text
 byte 0        2        4        6        8
      +--------+--------+--------+--------+------
      |  from  |   to   | length |checksum| data
      |  port  |  port  |        |        |
      +--------+--------+--------+--------+------
```

The length includes the 8 header bytes, so it is never below 8. There is no number for the order and nothing to confirm. Everything you had to build yourself in module 10, sequence numbers and retries, is missing here.

## TCP: twenty bytes or more

```text
 byte  0         1         2         3
      +-------------------+-------------------+
   0  |     from port     |      to port      |
      +-------------------+-------------------+
   4  |  seq: number of the first data byte   |
      +---------------------------------------+
   8  |  ack: next byte I expect from you     |
      +---------+---------+-------------------+
  12  | len|  - |  flags  |      window       |
      +---------+---------+-------------------+
  16  |     checksum      |      urgent       |
      +-------------------+-------------------+
  20  |  options (common), then the data      |
```

The ports are in the same place as in UDP. The rest is the machinery behind "everything arrives, in order":

- **seq** numbers the bytes, not the segments. A connection starts at a random number.
- **ack** says "I have everything before this number".
- **window** says how much more the receiver can take. This is the backpressure from module 13, on the wire.
- **len** is the header length in units of 4 bytes, as in IPv4. But here it is in the **high** half of its byte. Options are common in TCP, so 20 is not the usual value.

The flags are single bits:

| Bit | Name | Meaning |
|---|---|---|
| `0x02` | SYN | I want to start a conversation |
| `0x10` | ACK | my ack number is valid |
| `0x08` | PSH | hand this to the program without waiting for more |
| `0x01` | FIN | I will not send any more |
| `0x04` | RST | stop: this connection does not exist here |

RST is what your program sees as `Connection refused` when it connects, and as `Connection reset by peer` later on.

Here is the conversation from module 06 again, recorded while the Pi sent `temp=21.50` and a newline to the laptop. The numbers are the end of `seq` and `ack`:

| Direction | Flags | seq | ack | data |
|---|---|---|---|---|
| Pi → laptop | SYN | …165 | 0 | 0 |
| laptop → Pi | SYN ACK | …243 | …166 | 0 |
| Pi → laptop | ACK | …166 | …244 | 0 |
| Pi → laptop | PSH ACK | …166 | …244 | 11 |
| laptop → Pi | ACK | …244 | …177 | 0 |

The laptop confirms 166 + 11 = 177. A SYN counts like one byte, and that is why the answer to 165 is 166. In module 07 you learned that TCP is a stream of bytes. In these numbers you can see it: nowhere does the header say "message".

## ICMP: the network talks about itself

> **Key term — ICMP:** the Internet Control Message Protocol. Machines and routers use it for questions and complaints about delivery. It has no ports, because no program is addressed. The kernel answers.

```text
 byte 0      1      2          4          6         8
      +------+------+----------+----------+---------+-----
      | type | code | checksum |    id    |   seq   | data
      +------+------+----------+----------+---------+-----
```

| type | code | Meaning |
|---|---|---|
| 8 | 0 | echo request: "are you there?" |
| 0 | 0 | echo reply |
| 3 | 1 | destination unreachable: no such machine |
| 3 | 3 | destination unreachable: no program on that UDP port |
| 11 | 0 | the ttl reached 0 on the way |

`ping` sends type 8 and waits for type 0. The fields `id` and `seq` have this meaning only in echo messages.

A UDP datagram to a closed port gets the answer type 3, code 3. The complaint carries the first bytes of your datagram, so that your kernel can tell which program should hear about it.

## See it in C++

`demos/three_envelopes.cpp` reads one recorded packet of each kind:

```cpp
// What stands behind an IPv4 header? Three recorded packets, three different answers.
#include <cstdint>
#include <iostream>
#include <string>

#include "nk/bytes.hpp"

// Recorded in the practice network. The Ethernet and IPv4 headers (34 bytes) are already removed.
const nk::Bytes tcp_segment{   // the Pi opens a connection to port 9000 of the laptop
    0x9b, 0x54, 0x23, 0x28, 0xad, 0x1b, 0x14, 0xcd, 0x00, 0x00, 0x00, 0x00, 0xa0, 0x02,
    0xfa, 0xf0, 0x83, 0xc8, 0x00, 0x00, 0x02, 0x04, 0x05, 0xb4, 0x04, 0x02, 0x08, 0x0a,
    0xd9, 0x9b, 0x94, 0xe4, 0x00, 0x00, 0x00, 0x00, 0x01, 0x03, 0x03, 0x0a};
const nk::Bytes udp_datagram{  // the Pi sends "hi" and a newline to port 9001 of the laptop
    0xcd, 0xd6, 0x23, 0x29, 0x00, 0x0b, 0x83, 0xb6, 0x68, 0x69, 0x0a};
const nk::Bytes icmp_message{  // the start of a ping from the laptop
    0x08, 0x00, 0x83, 0x8c, 0x29, 0x0f, 0x00, 0x01, 0x27, 0x16, 0x2d, 0x6b};

void show_tcp(nk::ByteReader in) {
  std::cout << "TCP   port " << in.u16();
  std::cout << " to " << in.u16();
  std::cout << ", seq " << in.u32();
  std::cout << ", ack " << in.u32() << "\n";
  const std::size_t header_length = (in.u8() >> 4) * std::size_t{4};
  const std::uint8_t flags = in.u8();
  std::cout << "      header " << header_length << " bytes, flags";
  if (flags & 0x02) std::cout << " SYN";
  if (flags & 0x01) std::cout << " FIN";
  if (flags & 0x04) std::cout << " RST";
  if (flags & 0x08) std::cout << " PSH";
  if (flags & 0x10) std::cout << " ACK";
  std::cout << ", window " << in.u16() << "\n";
}

void show_udp(nk::ByteReader in) {
  std::cout << "UDP   port " << in.u16();
  std::cout << " to " << in.u16();
  std::cout << ", length " << in.u16() << "\n";
  in.u16();   // checksum
  std::cout << "      data: " << nk::to_text(in.bytes(in.remaining()));
}

void show_icmp(nk::ByteReader in) {
  std::cout << "ICMP  type " << int{in.u8()};   // int: a uint8_t would print as a character
  std::cout << ", code " << int{in.u8()};
  in.u16();   // checksum
  std::cout << ", id " << in.u16();
  std::cout << ", seq " << in.u16() << "\n";
}

int main() {
  try {
    show_tcp(nk::ByteReader(tcp_segment));
    show_udp(nk::ByteReader(udp_datagram));
    show_icmp(nk::ByteReader(icmp_message));
  } catch (const nk::ParseError& error) {
    std::cerr << "damaged packet: " << error.what() << "\n";
    return 1;
  }
}
```

The lines that matter:

- `show_tcp(nk::ByteReader in)` takes the reader **by value**. Each function gets its own copy with its own position. A `ByteReader` holds a view and a position, so the copy is cheap.
- `(in.u8() >> 4) * 4` is the header length of TCP. Compare it with `& 0x0F` for IPv4. It is the same idea in the other half of the byte.
- Each flag has its own `if` with `&`. Several can be set at the same time, so `flags == 0x10` would miss PSH ACK.
- Every field is read, even the checksum that nobody uses here. `in.u16();` moves the reader on. Leave it out, and every later field is wrong.
- `int{in.u8()}` turns the byte into a number, for the reason you know from lesson 2.

## Run it

```text
pi@sentinel:~/course/code/build/m18 $ ./three_envelopes
TCP   port 39764 to 9000, seq 2904233165, ack 0
      header 40 bytes, flags SYN, window 64240
UDP   port 52694 to 9001, length 11
      data: hi
ICMP  type 8, code 0, id 10511, seq 1
```

The TCP header has 40 bytes, so 20 of them are options. At the start of a conversation, both sides use them to say what they can do. One option, `02 04 05 b4`, says: "send me at most 0x05b4 = 1460 data bytes per segment". 1460 plus two headers of 20 bytes makes 1500, the MTU from module 10.

UDP: the length is 11, for 8 bytes of header, `hi` and a newline.

> **Common mistake:** Reading ports from ICMP. A parser that skips the check of the protocol field finds "port 2048" in every ping. That is the type 8 and the code 0, read as one number.

> **Pi 4B limit:** An SSH key press costs a frame of about 100 bytes for a few bytes of text, and one more for the acknowledgement. At Gigabit speed, tiny frames would arrive faster than one of the Pi's four cores can parse and print them. A sniffer on the Pi must be choosy. The tutorial lets the kernel do a part of the choosing.

> **On the bench:** Module 06 showed the handshake with `tcpdump -q`. Run it again without `-q`, `sudo tcpdump -n -i lo port 9000`, and send a line with `nc`. Find seq, ack, win and the flags. tcpdump writes ACK as a dot, and after the handshake it counts seq and ack from 1, to spare your eyes.

## Check yourself

1. The byte at position 12 of a TCP header is `0x80`. Where does the data start?

<details><summary>Answer</summary>At byte 32. The high half is 8, and 8 × 4 = 32. This is the 32-byte header from module 06.</details>

2. A UDP header has the length field 5. What do you do with it?

<details><summary>Answer</summary>Refuse it with <code>ParseError</code>. The length includes the 8 header bytes, so 5 is impossible, and 5 − 8 would wrap round.</details>

3. The Pi sent bytes with seq 1000 and 50 bytes of data. The answer has ack 1000. What does it mean?

<details><summary>Answer</summary>The other side still waits for byte 1000. Your 50 bytes have not arrived, or not yet. If it goes on, your kernel sends them again.</details>

## Recap

- UDP has 8 bytes: two ports, a length that includes the header, a checksum.
- TCP numbers bytes. The header length is in the high four bits, and options are normal.
- ICMP has no ports. Type and code say what it is about; echo messages add id and seq.

All three headers, and the IPv4 header too, contain a checksum that we have skipped each time. It is one small piece of arithmetic, and it is behind all four.
