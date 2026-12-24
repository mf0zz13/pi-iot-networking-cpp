# One reading, four layers

**Where we are.** In module 05 your Pi read a real temperature over I2C and put it in a `Reading`. In module 04 you learned to pack values into bytes and unpack them again. The bytes are ready, but they are stuck on the board. This module follows one reading from the Pi to a server far away, and explains each thing it meets on the road.

You will not send data from C++ yet; that starts in module 07. First you learn what happens to the bytes once they leave your program, because every later error message is about one of these steps.

## The idea: a letter inside a letter

Suppose you write "21.50 degrees" on a card for somebody in another country. You do not carry it there. You put the card in an envelope with the person's desk number. That goes into a bigger envelope with the street address. That goes into a mail bag with a tag that says "next stop: the town post office".

Each helper on the way reads only its own envelope. The van driver reads the tag on the bag. The post office opens the bag and reads the street address. Only the person at the desk reads the card.

Networks work the same way. Your bytes are wrapped several times, and each wrapper is a **header**: a few bytes, placed in front, that tell one helper what to do.

> **Key term — Layer:** one job in the delivery, together with the header that belongs to it. A layer uses the layer below it and does not look inside what the layer above hands it.

## The four layers, exactly

```text
 application   temp=21.50
                   |
 transport     [TCP| temp=21.50 ]          = segment
                   |
 internet      [IP [TCP| temp=21.50 ]]     = packet
                   |
 link      [Eth[IP [TCP| temp=21.50 ]]]    = frame
                   |
               cable or radio
```

| Layer | Question it answers | Address it uses | Its unit | Lesson |
|---|---|---|---|---|
| application | What does the data mean? | names, topics (later modules) | message | from module 07 |
| transport | Which program on that machine? | port number | segment | 5 |
| internet | Which machine in the world? | IP address | packet | 3 and 4 |
| link | Which device on this cable or Wi-Fi? | MAC address | frame | 2 |

Read the last column but one with care. People say "packet" for everything, and so will you. When precision matters, a **frame** is what travels on one cable or one Wi-Fi network, a **packet** is what travels from machine to machine, and a **segment** is one piece of a TCP conversation.

The reading goes down the layers on your Pi and gains a header at each step. On the server it goes up and loses them again. In between are routers. A router removes the link header, looks at the internet header, and puts the packet into a **new** frame for the next stretch of cable.

Each such stretch, from one device to the next, is called a **hop**. So the packet lives for the whole journey, and a frame lives for one hop.

> **Common mistake:** Learning the layers as a list for an exam. Use them as a checklist for a broken connection instead. Is there a link? Do I have an IP address? Can I reach the router? Does a program listen on that port? You will check in this order in every later module.

You will also meet a model with seven layers. It splits the same work into more boxes. Four are enough for everything we build.

## Why split the work?

Your Pi has **Ethernet**, the network cable, and Wi-Fi, a radio. They are different hardware with different rules. Your C++ code will not contain a single line about either, because only the link layer changes. In the same way, the router in your hallway carries temperature readings, films and games, and has no idea which is which.

> **Pi 4B limit:** The board has exactly one Ethernet connector and one Wi-Fi radio. Because of the layers, a device program can use either without a change. That is why Sentinel, your final project, asks for a server's address and never for "the cable".

## See it in C++

Here is a real frame. It was recorded in a small practice network, described below, while the machine that plays the Pi sent `temp=21.50` to a server, with a tool called `tcpdump` that you meet in the next lesson. The program opens it like a set of nested envelopes. It uses `nk::ByteReader`, which you built in module 04.

```cpp
// Opens one captured frame, envelope by envelope, until the temperature reading falls out.
#include <cstddef>
#include <iomanip>
#include <iostream>
#include <string>

#include "nk/bytes.hpp"

// 77 bytes, recorded in the practice network on their way from the Pi to the router.
const nk::Bytes captured{
    0x3c, 0x84, 0x6a, 0x10, 0x22, 0x01, 0xdc, 0xa6, 0x32, 0x4b, 0x07, 0x1e, 0x08, 0x00,  // link
    0x45, 0x00, 0x00, 0x3f, 0x98, 0x67, 0x40, 0x00, 0x40, 0x06,                          // internet
    0xa4, 0x6c, 0xc0, 0xa8, 0x01, 0x32, 0xcb, 0x00, 0x71, 0x0a,
    0x97, 0x7e, 0x23, 0x28, 0x96, 0xe7, 0xec, 0x2e, 0x12, 0xd2, 0x46, 0x61, 0x80, 0x18,  // transport
    0x00, 0x3f, 0xfe, 0x16, 0x00, 0x00, 0x01, 0x01, 0x08, 0x0a, 0x9d, 0x8e, 0xa6, 0x77,
    0xee, 0x6a, 0x26, 0xc8,
    0x74, 0x65, 0x6d, 0x70, 0x3d, 0x32, 0x31, 0x2e, 0x35, 0x30, 0x0a};                   // application

void show(const std::string& layer, std::size_t header, std::size_t inside) {
  std::cout << std::left << std::setw(12) << layer << std::right << std::setw(3) << header
            << " bytes of header, " << std::setw(2) << inside << " bytes inside\n";
}

int main() {
  try {
    nk::ByteReader frame(captured);
    std::cout << "frame on the cable: " << frame.remaining() << " bytes\n";

    frame.bytes(14);   // an Ethernet header is always 14 bytes
    show("link", 14, frame.remaining());

    // The header states its own length: the low 4 bits of its first byte, counted in 4-byte units.
    const std::size_t ip_header = (frame.u8() & 0x0F) * 4u;
    frame.bytes(ip_header - 1);   // minus the byte we have already read
    show("internet", ip_header, frame.remaining());

    // The transport header does the same in the HIGH 4 bits of its byte number 12.
    frame.bytes(12);
    const std::size_t tcp_header = (frame.u8() >> 4) * 4u;
    frame.bytes(tcp_header - 13);
    show("transport", tcp_header, frame.remaining());

    std::cout << "application: " << nk::to_text(frame.bytes(frame.remaining()));
  } catch (const nk::ParseError& error) {
    std::cerr << "damaged frame: " << error.what() << "\n";
    return 1;
  }
}
```

The lines that matter:

- `frame.bytes(14)` skips the Ethernet header, which always has the same size. We ignore the result: today we only want to know how thick each envelope is.
- `(frame.u8() & 0x0F) * 4u` is module 04 at work. An IP header can vary in length, so it carries its own length in the low 4 bits of its first byte. That byte is `0x45`. The mask leaves 5, and 5 units of 4 bytes are 20 bytes.
- The transport header does the same, but in the **high** 4 bits, so we shift instead of masking. The byte is `0x80`, which gives 8 units, or 32 bytes.
- What is left belongs to the application. No layer below knows that it is a temperature.
- A damaged frame would make `ByteReader` throw `ParseError`. Bytes from a network are never trusted.

Module 18 reads every field of these headers. For now, the sizes are enough.

## Run it

```text
pi@sentinel:~ $ cd ~/course/code
$ g++ -std=c++20 -Wall -Wextra -Wpedantic -I netkit/include \
    m06-how-networks-work/demos/peel_frame.cpp -o /tmp/peel_frame
$ /tmp/peel_frame
frame on the cable: 77 bytes
link         14 bytes of header, 63 bytes inside
internet     20 bytes of header, 43 bytes inside
transport    32 bytes of header, 11 bytes inside
application: temp=21.50
```

The other demos of this module are compiled in the same way; only the name changes.

Look at the numbers. Your reading is 11 bytes: ten characters and a newline. The envelopes are 66 bytes. The hardware adds a few more that software never sees. A device that sends one tiny reading at a time spends most of its traffic on envelopes. Keep that in mind for the day you decide how often Sentinel should report.

> **On the bench:** Nothing new to wire. Keep the circuit from module 05 connected; the LEDs come back in the tutorial.

## The practice network

The frame above, and most output in this module, was recorded on a small practice network built in software. Every machine in it keeps the same address through the whole module:

```text
  Pi  192.168.1.50 ---+
                      |   +---------+
                      +---| router  |--- internet ---+
                      |   +---------+                |
  laptop .1.23 -------+   inside:  192.168.1.1       |
                          outside: 198.51.100.7      |
                                       server 203.0.113.10
```

Your own addresses will differ. When you see `192.168.1.50` in this text, think "my Pi's address". The addresses that start with 198.51.100 and 203.0.113 are reserved for examples, so nobody really has them.

## Check yourself

1. A packet crosses three routers on its way to the server. How many different frames carried it?

<details><summary>Answer</summary>Four: Pi to router 1, router 1 to router 2, router 2 to router 3, router 3 to server. Each router takes the packet out of its frame and puts it into a new one.</details>

2. In the demo the first byte of the IP header is `0x45`. What would the program print for the internet layer if that byte were `0x46`?

<details><summary>Answer</summary>The low 4 bits would be 6, so the header would be 6 × 4 = 24 bytes, and 39 bytes would be left inside.</details>

3. Why does your router not need an update when you invent a new message format?

<details><summary>Answer</summary>It reads only the link and internet headers. The message is application data, and it is carried without being looked at.</details>

## Recap

- Data is wrapped in headers: transport, internet, link. Each layer reads its own.
- A frame lives for one hop. The packet inside travels the whole way.
- Small messages cost mostly envelope: 66 bytes of headers for an 11-byte reading.

The outermost envelope is the first to be read, so we start there: the link between your Pi and the box at the other end of the cable.
