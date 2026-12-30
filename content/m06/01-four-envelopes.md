# One reading, four envelopes

**Where we are.** At the end of module 05 a number stood on your screen: 23.3125 degrees, read by your own code. Nobody outside the room knows about it. This module follows such a reading from the Pi to a server far away, and looks at each thing that it meets on the road. You don't send it from C++ yet; that is module 07. First you learn what happens to the bytes after they leave a program, because every network error that you will ever see comes from one of these places.

## Before you start

Log in to the Pi, fetch what has changed, build this module, and install two tools that later lessons need:

```text
pi@sentinel:~ $ git -C ~/course pull
pi@sentinel:~ $ sudo apt install -y tcpdump netcat-openbsd
pi@sentinel:~ $ cd ~/course/code
pi@sentinel:~/course/code $ cmake -S m06-how-networks-work -B build/m06
pi@sentinel:~/course/code $ cmake --build build/m06 -j2
```

All commands of the lessons run in `~/course/code`. The breadboard stays as it is. Its LEDs come back in the tutorial.

## A letter inside a letter

You write "21.50 degrees" on a card for somebody in another country. You don't carry it there yourself. You put it into an envelope with the number of that person's desk. This goes into a bigger envelope with the street address. And that goes into a mail bag with a tag: "next stop: the post office in town".

Each helper reads only the envelope that is meant for them. The driver reads the tag on the bag. The post office opens the bag and reads the street address. Only the person at the desk reads the card.

Networks do the same with bytes. Each wrapper is a **header**: a few bytes in front that tell one helper what to do.

> **Key term — layer:** one job in the delivery, together with the header that belongs to it. A layer uses the one below it, and never looks inside what the one above hands it.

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

| Layer | The question it answers | Its address | Its unit | Lesson |
|---|---|---|---|---|
| application | What does it mean? | names (later modules) | message | from module 07 |
| transport | Which program? | port number | segment | 10 and 11 |
| internet | Which machine in the world? | IP address | packet | 4 to 9, and 12 |
| link | Which device on this cable? | MAC address | frame | 2 and 3 |

People say "packet" for everything, and so will you. When it matters, a **frame** is what travels on one cable, a **packet** is what travels from machine to machine, and a **segment** is a piece of a TCP conversation.

On the Pi the reading goes down the layers, and gains a header at each. On the server it goes up, and loses them again. In between stand **routers**: machines that pass packets on from one network to the next. A router takes the packet out of its frame, reads the address, and puts it into a **new** frame for the next stretch. Such a stretch is called a **hop**.

So the packet lives for the whole journey, and a frame lives for one hop.

<!-- visual: the packet from the Pi over two routers to the server. Places: Pi, router 1, router 2, server. At each router the outer envelope (frame, with from and to MAC names) comes off and a new one goes on; the packet inside (from 192.168.1.50, to 203.0.113.10) stays the same. Fields show the frame's from/to and the packet's from/to. Leave out NAT, or say so: lesson 12 changes the sender's address. -->

## Why split the work?

Your Pi has a network cable, called **Ethernet**, and Wi-Fi, a radio. They have nothing in common but their job. Your C++ code will not contain one line about either, because only the link layer changes. In the same way the box in your hallway carries readings, films and games, and can't tell which is which.

> **Pi 4B limit:** The board has one Ethernet connector and one Wi-Fi radio. Thanks to the layers, a program can use either without a change. That is why your finished device in module 22 asks for the address of a server, and never for "the cable".

> **Common mistake:** Learning the layers as a list for an exam. Use them as a checklist, from the bottom up. Is there a link? Do I have an address? Do I know a router? Does a program listen on that port? This module gives you one command and one small program for each question.

(You will also meet a model with seven layers. It cuts the same work into more slices. Four are enough for everything we build.)

## See it in C++

Here is a real frame, 77 bytes long. It was recorded while a Pi sent `temp=21.50` to a server. `demos/peel_frame.cpp` opens it envelope by envelope, with your `ByteReader` from module 04:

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

- `frame.bytes(14)` steps over the link header. It always has the same size. Today we only want to know how thick each envelope is, so we ignore the result.
- `(frame.u8() & 0x0F) * 4u` is a mask from module 04. The internet header can vary in length, so it carries that length in the low 4 bits of its first byte. The byte is `0x45`. The mask leaves 5, and 5 units of 4 bytes are 20.
- The transport header does the same in the **high** 4 bits, so there we shift. The byte is `0x80`: 8 units, 32 bytes.
- What is left belongs to the application. No layer below knows that it is a temperature.
- A damaged frame makes `ByteReader` throw a `ParseError`. Bytes from a network are never trusted.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m06/peel_frame
frame on the cable: 77 bytes
link         14 bytes of header, 63 bytes inside
internet     20 bytes of header, 43 bytes inside
transport    32 bytes of header, 11 bytes inside
application: temp=21.50
```

Your reading is 11 bytes: ten characters and a newline. The envelopes are 66 bytes. A device that sends one small reading at a time spends most of its traffic on wrapping. Lesson 11 turns that into numbers per day.

## The practice network

That frame, and most of the output in this module, was recorded in a small practice network built in software. Every machine in it keeps its address through the whole module:

```text
  Pi  192.168.1.50 ---+
                      |   +---------+
                      +---| router  |--- internet ---+
                      |   +---------+                |
  laptop .1.23 -------+   inside:  192.168.1.1       |
                          outside: 198.51.100.7      |
                                       server 203.0.113.10
```

Your own addresses will differ. When you read `192.168.1.50`, think "my Pi's address". The addresses that begin with 198.51.100 and 203.0.113 are reserved for examples, so nobody really has them, and you can't reach them.

> **On the bench:** Run `./build/m06/peel_frame`. Then find the reading in the array with your eyes. Which byte is the point in `21.50`? Module 04, lesson 9, has the table. (It is `2e`, the eighth byte of the last line.)

## Check yourself

1. A packet crosses three routers on its way to the server. How many frames carried it?

<details><summary>Answer</summary>Four: Pi to router 1, router 1 to router 2, router 2 to router 3, router 3 to the server. Each router takes the packet out of its frame and puts it into a new one.</details>

2. What would the program print for the internet layer if the first byte of that header were `0x46`?

<details><summary>Answer</summary>The low 4 bits would be 6, so 6 × 4 = 24 bytes of header, and 39 bytes inside.</details>

3. Why does your router need no update when you invent a new message format?

<details><summary>Answer</summary>It reads only the link and the internet header. The message is application data, and it carries that without looking at it.</details>

## Recap

- Data gets wrapped in headers: transport, then internet, then link. Each layer reads its own.
- A frame lives for one hop. The packet inside it travels the whole way.
- Small messages are mostly envelope: 66 bytes around an 11-byte reading.

The checklist starts at the bottom. So the first question is whether anything arrives at the other end of the cable at all.
