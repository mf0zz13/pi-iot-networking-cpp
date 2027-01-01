# An address in bytes

**Where we are.** In lesson 1 your program called another one. It handed `connect` a form with the address, and you didn't look at it closely. This lesson does, because mistakes in this form have a nasty habit: the program compiles, runs, and calls somebody else.

## One counter, many forms

At a post office there is one counter, and a form for each kind of delivery. The forms look different and have different sizes. But all of them say in the top line which form it is. The clerk reads that line first, and then knows how to read the rest.

`connect` is such a counter. It works for IPv4, for IPv6, and for kinds of networks that you will never use. It comes from the language C, which has no base classes. So there is one struct for each kind of address, and all of them begin with the same field, the **family**:

```text
 sockaddr         "some address"    [family| ? ]
                       ^
        a pointer to any form is turned into a
        pointer to this one, for the call
                       |
 sockaddr_in      IPv4, 16 bytes    [family|port|ip|....]
 sockaddr_in6     IPv6, 28 bytes    [family|port| ... ip]
```

You fill in the form that fits. Then you give `connect` a pointer to it, turned into the general type `sockaddr*`, and the size of the form:

```cpp
::connect(fd.get(), reinterpret_cast<const sockaddr*>(&peer), sizeof peer)
```

In module 03 you did the same thing with an interface: the caller sees a general `OutputPin`, and behind it is a specific one. There the compiler took care of it. Here you do it by hand, and nobody checks you.

> **Key term — address family:** the number in the first field of the form. `AF_INET` means IPv4, and `AF_INET6` means IPv6.

Module 04 said that a struct is not a message, and that you shouldn't look at one through a pointer to another type. That still holds. This is the exception that the kernel's own interface asks for. The layout is laid down by the kernel you are talking to, and the form never leaves the machine.

## Three fields, two of them turned round

| Field of `sockaddr_in` | Holds | Byte order |
|---|---|---|
| `sin_family` | `AF_INET` | the Pi's own |
| `sin_port` | the port | network order |
| `sin_addr.s_addr` | the IPv4 address | network order |

You know network byte order from module 04: the big end first. The Pi stores its numbers the other way round. For exactly this job there are ready-made functions:

| Function | Read it as | Turns |
|---|---|---|
| `htons` | host to network, short | 16 bits, for a port |
| `htonl` | host to network, long | 32 bits, for an IPv4 address |
| `ntohs`, `ntohl` | network to host | the same, on the way back |

Why is the family not turned round? It is a message to your own kernel only. The port and the address go out in the headers of the packet, so they lie ready in the order of the network.

## See it in C++

`demos/address_bytes.cpp` fills in the form twice, once properly and once without the conversions. Then it shows the bytes, and reads them the way the kernel does:

```cpp
// Shows the form that connect() gets: the bytes of a sockaddr_in, right and wrong.
//   address_bytes IP PORT      for example: address_bytes 192.168.1.23 9000
#include <arpa/inet.h>
#include <netinet/in.h>

#include <cstdint>
#include <exception>
#include <iostream>
#include <string>

#include "call.hpp"   // for parse_number
#include "nk/bytes.hpp"
#include "nk/ipv4.hpp"

void show(const std::string& title, const sockaddr_in& form) {
  const auto* first = reinterpret_cast<const std::uint8_t*>(&form);
  std::cout << title << "\n" << nk::hexdump(nk::ByteView(first, sizeof form));
  std::cout << "the kernel reads: port " << ntohs(form.sin_port) << " of "
            << nk::Ipv4Addr{ntohl(form.sin_addr.s_addr)}.to_string() << "\n\n";
}

int main(int argc, char** argv) {
  const auto ip = argc == 3 ? nk::Ipv4Addr::parse(argv[1]) : std::nullopt;
  if (!ip) {
    std::cerr << "usage: address_bytes IP PORT\n";
    return 2;
  }
  try {
    const auto port = static_cast<std::uint16_t>(parse_number(argv[2], 1, 65535));

    sockaddr_in form{};
    form.sin_family = AF_INET;
    form.sin_port = htons(port);
    form.sin_addr.s_addr = htonl(ip->value);
    show("with htons and htonl:", form);

    form.sin_port = port;               // the mistake: both conversions are left out
    form.sin_addr.s_addr = ip->value;
    show("without them:", form);
  } catch (const std::exception& problem) {
    std::cerr << "address_bytes: " << problem.what() << "\n";
    return 1;
  }
}
```

- `sockaddr_in form{};` sets every byte to zero. The struct has eight bytes at the end that nobody uses, and nothing old should lie in them.
- `form.sin_addr` is a struct in the struct, for historical reasons. It has a single field, `s_addr`, and that is the address as a 32-bit number.
- `htonl(ip->value)`: your `Ipv4Addr` keeps the address in the Pi's own order, on purpose, so that it can calculate with it. This is the place to turn it round.
- `show` looks at the form through a pointer to bytes. That is always allowed.
- Nothing is called here. The program only shows forms.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m07/address_bytes 192.168.1.23 9000
with htons and htonl:
0000  02 00 23 28 c0 a8 01 17  00 00 00 00 00 00 00 00  |..#(............|
the kernel reads: port 9000 of 192.168.1.23

without them:
0000  02 00 28 23 17 01 a8 c0  00 00 00 00 00 00 00 00  |..(#............|
the kernel reads: port 10275 of 23.1.168.192
```

Go through the first hexdump with the table:

| Bytes | Field | Read |
|---|---|---|
| `02 00` | family | 2 is `AF_INET`, and the small end stands in front |
| `23 28` | port | 0x2328 is 9000 |
| `c0 a8 01 17` | address | 192, 168, 1, 23 |
| eight times `00` | nothing | unused |

In the second one, port and address are mirrored. The laptop in the next room has become a machine somewhere on the internet. Nothing in the program is wrong for the compiler. A port is a 16-bit number, and 10275 is one.

> **Common mistake:** Forgetting only `htons`. Then the address is right and the port is wrong, and the machine says "Connection refused". You check the server, the firewall and the cable. The trace is in the number: if a tool such as `strace` or `tcpdump` shows you a port that you never wrote, print it in hex. 10275 is 0x2823, and 9000 is 0x2328.

Some ports can't show the mistake. 0x2323 is 8995, and it is the same in both directions. So test with a port whose two bytes differ.

> **Coming from C#:** `new IPEndPoint(address, 9000)` does all this for you. In C and C++ the form is yours to fill in. After the lab, your own library does it whenever you call somebody. In module 08 you fill it in by hand again, for a server.

> **Pi 4B limit:** The Pi's processor puts the small end first, like your PC. There are machines on which `htons` changes nothing, and there the forgotten call works. "It works on my machine" is no proof with byte order.

> **On the bench:** Predict the first eight bytes for your laptop's address and port 5000, on paper. (5000 is 0x1388.) Then let `address_bytes` check you.

## Check yourself

1. A form begins with `02 00 1f 90 7f 00 00 01`. Whom does it call?

<details><summary>Answer</summary>IPv4, port 0x1F90 = 8080, address 127.0.0.1: a program on the same machine.</details>

2. Why does `connect` want the size, when it already has a pointer to the form?

<details><summary>Answer</summary>The pointer says only "some address". The forms have different sizes, 16 and 28 bytes here. The kernel has to know how many bytes behind the pointer belong to the form.</details>

3. Somebody writes `peer.sin_family = htons(AF_INET)`, to be on the safe side. What does the kernel see?

<details><summary>Answer</summary>The number 0x0200, 512, in place of 2. No kind of address has this number, so the call fails. The family is meant for the own kernel, and stays in its order.</details>

## Recap

- Each kind of address has its own struct. They all begin with the family, and `connect` gets a general pointer and the size.
- Port and address stand in network order: `htons` and `htonl` on the way in, `ntohs` and `ntohl` on the way out.
- Without the conversion the program compiles, and calls somebody else.

People don't remember 192.168.1.50. They remember `sentinel.local`. The next lesson turns names into forms.
