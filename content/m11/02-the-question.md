# The question: twelve bytes of header and a name without dots

**Where we are.** In lesson 1 `dig` asked a question for you. In module 04 you built messages with `ByteWriter`, and in module 10 you learned to send one datagram and wait for one datagram. That is all a DNS client needs. What is missing is the format: which bytes make up "what is the address of www.example.com?"

## A form with boxes

You designed SNP in module 09. DNS was designed by other people in the 1980s, for a world with little memory and slow lines. Think of a paper form. At the top are boxes of fixed size: a reference number, some boxes to tick, and "number of attached sheets". Below that come the sheets. Questions and answers use the same form.

## The message, exactly

```text
 +--------------------------+  offset 0
 | header        12 bytes   |
 +--------------------------+  offset 12
 | question                 |  what is asked
 +--------------------------+
 | answer records           |  empty in a question
 +--------------------------+
 | authority records        |  who is responsible
 +--------------------------+
 | additional records       |  useful extras
 +--------------------------+
```

The header is six numbers of 16 bits, big-endian, like everything in DNS:

| Offset | Field | In our question |
|---|---|---|
| 0 | id | a number we choose; the answer repeats it |
| 2 | flags | `0x0100` |
| 4 | number of questions | 1 |
| 6 | number of answers | 0 |
| 8 | number of authority records | 0 |
| 10 | number of additional records | 0 |

In the flags, each bit or group of bits has its own meaning. You know how to take them apart from module 04:

| Mask | Name | Meaning |
|---|---|---|
| `0x8000` | QR | 0 = question, 1 = answer |
| `0x0400` | AA | the server is the authority for this name |
| `0x0200` | TC | truncated: the answer did not fit |
| `0x0100` | RD | recursion desired: "please do the whole walk for me" |
| `0x0080` | RA | recursion available: "I do that kind of work" |
| `0x000F` | rcode | result: 0 fine, 2 server failed, 3 no such name |

`dig` prints the names in small letters: `flags: qr rd ra`. There was no `aa` in lesson 1, because the answer was a resolver's copy and did not come from the authority itself. A client that talks to a resolver sets RD and nothing else.

## A name without dots

A name is not sent as text with dots. It is cut into **labels**, the parts between the dots. Each label is sent as one length byte and then its characters. A length of 0 ends the name. You know this idea as a length prefix from module 09.

```text
 www.example.com

 03  w w w   07  e x a m p l e   03  c o m   00
 |           |                   |           |
 length 3    length 7            length 3    end
```

Three limits belong to the format:

| Limit | Value | Reason |
|---|---|---|
| label | 1 to 63 bytes | the top two bits of the length byte have another job (lesson 3) |
| name in the message | 255 bytes | counts all length bytes and the final 0 |
| name as text | 253 characters | the same limit, seen from the other side |

Where does 253 come from? Each dot in the text turns into a length byte. Two bytes have no counterpart in the text: the first length byte and the final 0. So 255 - 2 = 253.

An **empty** label would be sent as a length of 0, and a 0 ends the name. If you do not refuse `a..b`, you send the name `a`, followed by bytes that the server will misread. There is one exception that you may meet: `example.com.` with a dot at the end is a legal way to write "starting at the root". Remove that one dot first.

> **Key term — label:** one part of a name, between two dots.

## Type and class

After the name come two numbers of 16 bits. The **class** is always 1, for the internet. The **type** says what you want to know:

| Type | Number | The answer holds |
|---|---|---|
| A | 1 | an IPv4 address |
| CNAME | 5 | another name: "this is an alias, look there" |
| TXT | 16 | text |
| AAAA | 28 | an IPv6 address |

In our library these are an `enum class DnsType : std::uint16_t`. The part after the colon fixes the size, as in `MsgType` in module 09. To write one into a message, convert it: `out.u16(static_cast<std::uint16_t>(type))`.

## See it in C++

`demos/build_query.cpp` builds the question. The three labels are written out one by one here. Cutting a name at its dots will be your work in the lab.

```cpp
// Builds the question "what is the address of www.example.com?" and shows its bytes.
#include <iostream>
#include <string_view>

#include "nk/bytes.hpp"

// One part of a name: its length, then its characters.
void put_label(nk::ByteWriter& out, std::string_view label) {
  out.u8(static_cast<std::uint8_t>(label.size())).text(label);
}

int main() {
  nk::ByteWriter out;

  // Header: six numbers of 16 bits.
  out.u16(0x6056);   // id: any number; the answer must repeat it
  out.u16(0x0100);   // flags: "recursion desired", please do the whole search for me
  out.u16(1);        // one question follows
  out.u16(0);        // no answers: we are asking
  out.u16(0);        // no authority records
  out.u16(0);        // no additional records

  // Question: name, type, class.
  put_label(out, "www");
  put_label(out, "example");
  put_label(out, "com");
  out.u8(0);         // a label of length 0 ends the name
  out.u16(1);        // type A: an IPv4 address
  out.u16(1);        // class IN: the internet

  std::cout << out.size() << " bytes\n" << nk::hexdump(out.view());
}
```

- The header is six calls of `u16`. `ByteWriter` takes care of the byte order.
- `put_label` writes the length and then the text. The cast to `std::uint8_t` would silently cut a length above 255. This demo knows its labels. A library does not, and has to check first.
- `out.u8(0)` ends the name. Forget it, and the server takes the type for the next label.
- The id is fixed here so that you can compare the output. A real client must not do that. Lesson 5 explains why.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m11/build_query
33 bytes
0000  60 56 01 00 00 01 00 00  00 00 00 00 03 77 77 77  |`V...........www|
0010  07 65 78 61 6d 70 6c 65  03 63 6f 6d 00 00 01 00  |.example.com....|
0020  01                                                |.|
```

12 bytes of header, 17 bytes of name, 4 bytes of type and class: 33.

Is it right? Compare it with a program that has been right for decades. Let `nc` play a server that never answers, and store what `dig` sends to it. Open two SSH windows. In the first:

```text
$ nc -u -l 127.0.0.1 5320 > /tmp/q.bin
```

In the second:

```text
$ dig @127.0.0.1 -p 5320 +noedns +tries=1 +time=1 www.example.com
;; communications error to 127.0.0.1#5320: timed out
```

`@` names the server and `-p` the port. Nobody answers, so `dig` gives up after a second. Stop `nc` with Ctrl-C and look at the file with `od`, which you know from module 04:

```text
$ od -A d -t x1z /tmp/q.bin
0000000 a5 ae 01 20 00 01 00 00 00 00 00 00 03 77 77 77  >... .........www<
0000016 07 65 78 61 6d 70 6c 65 03 63 6f 6d 00 00 01 00  >.example.com....<
0000032 01                                               >.<
0000033
```

Also 33 bytes. Two places differ. The id is random, as it should be. The flags are `0x0120` and not `0x0100`: `dig` sets one more bit, which belongs to a security extension called DNSSEC. We do not use it.

> **On the bench:** Watch a real question leave the Pi. In one window run `sudo tcpdump -n -X -i eth0 udp port 53` (or `wlan0`), in the other `dig +noedns www.example.com`. `sudo` is needed because recording a network interface is reserved for the administrator. In the hexdump, your 33 bytes start after 28 bytes of IP and UDP header.

> **Pi 4B limit:** The Pi 4B has two network interfaces, and each network brings its own DNS server. With a cable and Wi-Fi plugged in, `/etc/resolv.conf` can name two servers from two networks. A device program should not guess which one works at this moment. That is one reason why `dns_lookup`, which you write in the lab, takes the server as an argument.

> **Common mistake:** Sending the name as `15` followed by `www.example.com`, with the dots inside. It looks sensible, and it is a legal label. It asks for a name in the root zone that contains two dots. The answer is "no such name".

## Check yourself

1. How many bytes does the question for `pi.example`, type A, have in total?

<details><summary>Answer</summary>28. The header has 12, the name 1 + 2 + 1 + 7 + 1 = 12, type and class 4.</details>

2. Flags of an answer are `0x8183`. What do you know?

<details><summary>Answer</summary>It is an answer (0x8000), recursion was desired (0x0100) and is available (0x0080), and the rcode is 3: the name does not exist.</details>

3. Why can a label not be 64 bytes long?

<details><summary>Answer</summary>64 is 0x40, and that sets one of the top two bits of the length byte. Those bits are reserved for another purpose.</details>

## Recap

- A DNS message has a header of 12 bytes and up to four sections.
- A name is sent as labels, each with its length in front, and ends with a 0.
- `nc`, `od` and `dig` let you check your bytes against a trusted program.

You can ask. Next comes the answer, and you take it apart with a pencil before any program does.
