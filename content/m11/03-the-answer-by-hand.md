# The answer: 49 real bytes and a pencil

**Where we are.** In lesson 2 you built a question of 33 bytes for `www.example.com`. A server answers with a message in the same format, with one more section filled in. In module 09 you decoded an SNP frame by hand. Now you do that with a message from the real internet, before you write any parser. Whoever has once walked through the bytes on paper finds the bugs in the code much faster.

## Like reading a receipt

A receipt repeats what you ordered and then adds the price. A DNS answer does the same. It starts with the same id, repeats your question word for word, and then adds **records**.

> **Key term — record:** one fact about one name: name, type, class, TTL, length of the data, data.

```text
 name   type   class  TTL      length  data
 +------+------+------+--------+-------+----------+
 | ...  | u16  | u16  |  u32   |  u16  | length   |
 |      |      |      |        |       | bytes    |
 +------+------+------+--------+-------+----------+
```

All records in all three record sections look like this. The length lets you skip a record whose type you do not know. What the data means depends on the type:

| Type | The data holds |
|---|---|
| A (1) | 4 bytes, the IPv4 address |
| AAAA (28) | 16 bytes, the IPv6 address |
| CNAME (5) | a name, in the same format as every name in the message |
| TXT (16) | one or more pieces: a length byte, then that many characters. Joined, they give the text |

TXT needs pieces because a single length byte can only count to 255.

## One new thing: the pointer

The answer has to say which name it is about. That name already stands in the question. Sending it again would waste 17 bytes, and DNS messages were meant to fit into one small datagram. So a name may end with a **compression pointer**: two bytes that mean "continue reading at this offset of the message".

How does a reader know that it is not a label? By the top two bits. A label is at most 63 bytes long, so its length byte always starts with the bits `00`. A pointer starts with `11`:

```text
 0 0 L L L L L L            a label of L bytes
 1 1 T T T T T T  T T T T T T T T
                            a pointer to offset T
```

The other 14 bits are the target, counted from the first byte of the **header**. In hex, a pointer is easy to spot: its first byte is `c0` or a little above.

> **Key term — compression pointer:** two bytes that stand for the rest of a name. The top two bits are 1, the lower 14 bits are an offset from the start of the message.

## Your turn: decode this

These 49 bytes are a genuine answer from a resolver. They are printed in Julia Evans' free online book "Implement DNS in a weekend". The numbers on the left are decimal offsets, eight bytes per line:

```text
  0   60 56 81 80 00 01 00 01
  8   00 00 00 00 03 77 77 77
 16   07 65 78 61 6d 70 6c 65
 24   03 63 6f 6d 00 00 01 00
 32   01 c0 0c 00 01 00 01 00
 40   00 52 9b 00 04 5d b8 d8
 48   22
```

Take a sheet of paper and answer in this order. Write down the offset of every field, not only its value. An ASCII table helps: `61` is `a`, `77` is `w`. Do not open the answers yet.

1. Id, flags, and the four counts. Is it an answer? Did it work? How many records are there?
2. The question: which labels, which type, which class? At which offset does the question end?
3. The record's name. Is it a label or a pointer? Where does it lead?
4. Type, class, TTL and length of the record. How many hours is the TTL?
5. The data. Which address is it?
6. Is anything left over?

<details><summary>Answer 1: the header, offsets 0 to 11</summary>
Id <code>6056</code>, the same as in our question. Flags <code>8180</code>: bit 0x8000 says answer, 0x0100 recursion was desired, 0x0080 it is available. The lowest four bits are 0, so it worked. One question, one answer, no authority records, no additional records.</details>

<details><summary>Answer 2: the question, offsets 12 to 32</summary>
<code>03 77 77 77</code> is "www" at 12, <code>07 65…</code> is "example" at 16, <code>03 63 6f 6d</code> is "com" at 24, and the 0 at 28 ends the name. Type <code>0001</code> at 29 is A, class <code>0001</code> at 31 is the internet. The question ends after offset 32.</details>

<details><summary>Answer 3: the name, offsets 33 and 34</summary>
<code>c0 0c</code>. The top bits of c0 are 11, so it is a pointer. Without those two bits, 000c is left, which is 12. At offset 12 stands www.example.com.</details>

<details><summary>Answer 4: offsets 35 to 44</summary>
Type <code>0001</code> at 35, class <code>0001</code> at 37. The TTL has four bytes at 39: <code>00 00 52 9b</code>. That is 0x529b = 21147 seconds, almost six hours. The length at 43 is <code>0004</code>.</details>

<details><summary>Answer 5: the data, offsets 45 to 48</summary>
<code>5d b8 d8 22</code> is 93, 184, 216, 34. The address is 93.184.216.34.</details>

<details><summary>Answer 6: the end</summary>
The last byte is at offset 48. 49 bytes were announced and all are used.</details>

If a step went wrong, look at the offsets first. The most common slip is to forget the 0 at offset 28, and from there on everything is shifted by one.

## See it in C++

`demos/decode_reply.cpp` walks the same way that you did, and prints the offset of every field. It reports a pointer, but does not follow it.

```cpp
// Takes a recorded DNS answer apart, field by field, and prints where each field stands.
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <string>

#include "nk/bytes.hpp"
#include "nk/ipv4.hpp"

// A real answer for www.example.com, published in "Implement DNS in a weekend" by Julia Evans.
const nk::Bytes recorded = {
    0x60, 0x56, 0x81, 0x80, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x03,
    0x77, 0x77, 0x77, 0x07, 0x65, 0x78, 0x61, 0x6d, 0x70, 0x6c, 0x65, 0x03, 0x63,
    0x6f, 0x6d, 0x00, 0x00, 0x01, 0x00, 0x01, 0xc0, 0x0c, 0x00, 0x01, 0x00, 0x01,
    0x00, 0x00, 0x52, 0x9b, 0x00, 0x04, 0x5d, 0xb8, 0xd8, 0x22};

void line(std::size_t offset, const std::string& field, const std::string& meaning) {
  std::cout << std::setw(3) << offset << "  " << std::left << std::setw(16) << field << std::right
            << meaning << "\n";
}

std::string hex(std::uint32_t value) {
  std::string text = "0x";
  for (int shift = 12; shift >= 0; shift -= 4) text += "0123456789abcdef"[value >> shift & 0xF];
  return text;
}

// Prints one name as it stands in the message. A pointer is reported, not followed.
void show_name(nk::ByteReader& in) {
  while (true) {
    const std::size_t offset = in.position();
    const std::uint8_t length = in.u8();
    if (length == 0) return line(offset, "name", "end of the name");
    if ((length & 0xC0) == 0xC0) {
      const unsigned target = (length & 0x3Fu) << 8 | in.u8();
      return line(offset, "name", "pointer: the name stands at offset " + std::to_string(target));
    }
    line(offset, "name", "label \"" + nk::to_text(in.bytes(length)) + "\"");
  }
}

void show_u16(nk::ByteReader& in, const std::string& field) {
  const std::size_t offset = in.position();
  line(offset, field, std::to_string(in.u16()));
}

int main() {
  nk::ByteReader in(recorded);

  std::cout << "--- header\n";
  line(0, "id", hex(in.u16()));
  const std::uint16_t flags = in.u16();
  line(2, "flags", hex(flags) + ((flags & 0x8000) != 0 ? ", an answer" : ", a question") +
                       ", rcode " + std::to_string(flags & 0x000F));
  show_u16(in, "questions");
  show_u16(in, "answers");
  show_u16(in, "authority");
  show_u16(in, "additional");

  std::cout << "--- question\n";
  show_name(in);
  show_u16(in, "type");
  show_u16(in, "class");

  std::cout << "--- answer\n";
  show_name(in);
  show_u16(in, "type");
  show_u16(in, "class");
  const std::size_t ttl_at = in.position();
  line(ttl_at, "ttl", std::to_string(in.u32()) + " seconds");
  show_u16(in, "data length");
  const std::size_t data_at = in.position();
  line(data_at, "data", nk::Ipv4Addr{in.u32()}.to_string());
  std::cout << in.remaining() << " bytes left over\n";
}
```

- `in.position()` is asked **before** each read, so the printed offset is the start of the field.
- `(length & 0xC0) == 0xC0` keeps only the top two bits and checks that **both** are set. `(length & 0xC0) != 0` would also accept `0x40` and `0x80`, which are neither label nor pointer.
- `(length & 0x3Fu) << 8 | in.u8()` removes the two marker bits, moves the rest up and adds the second byte.
- After a pointer, the function returns. A pointer always ends the name: there is no 0 after it.
- The address goes from `in.u32()` straight into `Ipv4Addr` from module 06, because both use the number itself and not its byte order.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m11/decode_reply
--- header
  0  id              0x6056
  2  flags           0x8180, an answer, rcode 0
  4  questions       1
  6  answers         1
  8  authority       0
 10  additional      0
--- question
 12  name            label "www"
 16  name            label "example"
 24  name            label "com"
 28  name            end of the name
 29  type            1
 31  class           1
--- answer
 33  name            pointer: the name stands at offset 12
 35  type            1
 37  class           1
 39  ttl             21147 seconds
 43  data length     4
 45  data            93.184.216.34
0 bytes left over
```

Compare the offsets with your paper.

> **Pi 4B limit:** 49 bytes of answer plus 28 bytes of UDP and IP header: the whole reply is 77 bytes. A DNS question costs a device next to nothing, in data or in time. That is why a small lookup makes a good test of "is there an internet?" on a Pi that must also do its real work.

> **On the bench:** Decode an answer of your own. Start `sudo tcpdump -n -X -i eth0 udp port 53` in one window (`wlan0` for Wi-Fi) and run `dig +noedns raspberrypi.com` in the other. In the second packet, skip 28 bytes and take your pencil. If you find a record of type 5, its data is not an address but a name, in the same format as every other name.

> **Common mistake:** Counting a pointer from the start of the UDP or IP header. The offset is counted from the first byte of the DNS message, the id. In a `tcpdump` hexdump you have to add 28.

## Check yourself

1. A record's name is `c0 29`. At which offset does the name stand?

<details><summary>Answer</summary>At 0x0029 = 41.</details>

2. A pointer is `c1 04`. Where does it lead?

<details><summary>Answer</summary>To 260. The lower six bits of c1 are 1, so the target is 0x0104. A program that uses only the second byte would go to 4.</details>

3. A record has type 99, which your program does not know. How does it get to the next record?

<details><summary>Answer</summary>It reads the data length and skips that many bytes.</details>

## Recap

- An answer repeats id and question, then adds records: name, type, class, TTL, length, data.
- The top two bits of a length byte tell a label (`00`) from a pointer (`11`).
- Offsets in pointers count from the first byte of the DNS message.

This message was honest. A pointer says "jump to this place", and so far we have not asked what happens if the sender is not honest.
