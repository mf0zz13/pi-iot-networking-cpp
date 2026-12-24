# A cable that ends in your program: TUN and TAP

**Where we are.** In lessons 1 and 2 the kernel did the routing, and you watched. In module 18 your tap, a packet socket, gave you *copies* of frames: the kernel handled the originals without asking you. A router written in C++ needs the originals. It must be able to hold a packet, change it, and send it on or drop it.

## An interface without hardware

Behind `eth0` there is a chip and a cable. The kernel does not really care about that. It hands packets to a driver and gets packets from it. A **TUN device** is an interface whose driver passes everything to a program. For the kernel it looks like any other interface: it has a name, addresses and routes. But its cable ends in your process.

> **Key term — TUN device:** a network interface made of software. What the kernel sends out through it, your program gets with `read`. What your program puts in with `write`, the kernel receives as if it had come from outside.

```text
  ping 10.9.0.77
       |
  kernel: route 10.9.0.0/24 -> ghost0
       |                         ^
       v                         |
  +---------- ghost0 ---------------+
       |                         ^
     read()                    write()
       v                         |
  +--------- your program ----------+
```

Watch the directions, because they are easy to mix up. `read` gives you what the kernel **sends**. `write` is what the kernel **receives**.

One `read` returns exactly one packet, and one `write` is exactly one packet, as with UDP in module 10. Nothing is glued together. VPN programs are built on this: they read packets from a TUN device, encrypt them and send them through a normal socket.

There is a second kind:

| | TUN | TAP |
|---|---|---|
| a packet starts with | the IPv4 or IPv6 header | the 14 bytes of the Ethernet header |
| MAC addresses, ARP | none | yes, as on a real cable |
| good for building | a router, a VPN | a switch |
| flag | `IFF_TUN` | `IFF_TAP` |

We build a router, so we take TUN.

Do not mix up the words. The *tap* of module 18 listens on an interface that exists and gets copies. A *TAP device* **is** an interface, and it gets the originals.

## Three steps to a TUN device

1. Open `/dev/net/tun`. You get a descriptor that is not yet connected to anything.
2. Fill a struct of type `ifreq` with the name you want and the flags.
3. Hand it over with `ioctl(fd, TUNSETIFF, &request)`. Now the interface exists, and the descriptor is its cable.

You know this pattern from module 03: open a device file, then ask for something special with `ioctl`.

The flag `IFF_NO_PI` must be there. Without it, the kernel puts four extra bytes in front of every packet. This is the start of a ping that we read without the flag:

```text
0000  00 00 08 00 45 00 00 54  43 16 40 00 40 01 e3 33
```

The IPv4 header begins with `45`, and it is in the fifth place. The `08 00` before it is the type, as in an Ethernet header. The first four bits of an IP packet state its version anyway, so we can do without.

## See it in C++

`demos/ghost.cpp` creates the interface `ghost0`. Behind it are 254 computers that do not exist. The program answers for all of them:

```cpp
// A network interface whose cable ends in this program. Behind it live 254 computers that do not
// exist: the program answers every ping to any of them. Needs sudo (or CAP_NET_ADMIN).
#include <fcntl.h>
#include <linux/if_tun.h>
#include <net/if.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <algorithm>
#include <cstring>
#include <iostream>

#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/packet.hpp"
#include "nk/unique_fd.hpp"

// Turns an echo request into its reply, in place. False if it is anything else.
bool answer(nk::Bytes& packet) {
  nk::ByteReader in(packet);
  const auto ip = nk::Ipv4Header::parse(in);
  if (ip.protocol != nk::Ipv4Header::kIcmp || ip.is_fragment()) return false;
  const std::size_t icmp_at = in.position();
  const auto icmp = nk::IcmpHeader::parse(in);
  if (icmp.type != nk::IcmpHeader::kEchoRequest) return false;
  std::cout << "ping for " << ip.dst.to_string() << ", seq " << icmp.seq << std::endl;

  // Bytes 12 to 15 are the sender, 16 to 19 the receiver. Swapping them does not change the sum,
  // so the checksum of the IP header stays right.
  std::swap_ranges(packet.begin() + 12, packet.begin() + 16, packet.begin() + 16);

  packet[icmp_at] = nk::IcmpHeader::kEchoReply;
  packet[icmp_at + 2] = packet[icmp_at + 3] = 0;   // the ICMP checksum covers the type: new one
  const auto sum = nk::internet_checksum(nk::ByteView(packet).subspan(icmp_at));
  packet[icmp_at + 2] = static_cast<std::uint8_t>(sum >> 8);
  packet[icmp_at + 3] = static_cast<std::uint8_t>(sum & 0xFF);
  return true;
}

int main() {
  try {
    const nk::UniqueFd tun(::open("/dev/net/tun", O_RDWR | O_CLOEXEC));
    if (!tun) nk::throw_errno("open /dev/net/tun");

    ifreq request{};
    std::strcpy(request.ifr_name, "ghost0");    // at most 15 characters and a zero
    request.ifr_flags = IFF_TUN | IFF_NO_PI;    // IP packets, and nothing in front of them
    if (::ioctl(tun.get(), TUNSETIFF, &request) < 0) nk::throw_errno("create ghost0 (needs sudo)");
    std::cout << request.ifr_name << " exists while I run. Ctrl-C ends it." << std::endl;

    nk::Bytes buffer(65536);
    while (true) {
      const ssize_t got = ::read(tun.get(), buffer.data(), buffer.size());   // one whole packet
      if (got < 0) nk::throw_errno("read ghost0");
      nk::Bytes packet(buffer.begin(), buffer.begin() + got);
      try {
        if (packet.at(0) >> 4 != 4) {
          std::cout << "version " << (packet[0] >> 4) << ", " << got << " bytes: ignored" << std::endl;
        } else if (answer(packet)) {
          if (::write(tun.get(), packet.data(), packet.size()) < 0) nk::throw_errno("write ghost0");
        }
      } catch (const nk::ParseError& problem) {
        std::cout << "ignored: " << problem.what() << std::endl;
      }
    }
  } catch (const std::system_error& problem) {
    std::cerr << "ghost: " << problem.what() << "\n";
    return 1;
  }
}
```

The lines that matter:

- `std::strcpy` into `ifr_name` is safe here, because `ghost0` is short and fixed. The field holds 16 bytes with the final zero, so a name has at most 15 characters. (The header `<net/if.h>` has a name for this 16: `IFNAMSIZ`.) If the name comes from outside, you must check that. In the lab you will.
- The buffer has 65536 bytes. If a packet is larger than the buffer, the rest is lost, as with UDP.
- `packet.at(0) >> 4` is the IP version. The kernel also sends IPv6 packets through every new interface, to look for neighbours. Nobody asked for them, and a program that expects only IPv4 trips over its very first packet.
- A `ParseError` ends the handling of one packet, never the program.

## Run it

```text
$ sudo ./build/m19/ghost
ghost0 exists while I run. Ctrl-C ends it.
```

In a second window, give the interface an address and switch it on. Until then, no route leads to it:

```text
$ sudo ip addr add 10.9.0.1/24 dev ghost0
$ sudo ip link set ghost0 up
$ ping -c 2 10.9.0.77
64 bytes from 10.9.0.77: icmp_seq=1 ttl=64 time=0.072 ms
64 bytes from 10.9.0.77: icmp_seq=2 ttl=64 time=0.064 ms
$ ping -c 1 10.9.0.200
64 bytes from 10.9.0.200: icmp_seq=1 ttl=64 time=2.39 ms
```

And in the first window:

```text
ping for 10.9.0.77, seq 1
ping for 10.9.0.77, seq 2
ping for 10.9.0.200, seq 1
```

On the Pi you also see a few lines such as `version 6, 48 bytes: ignored`; the PC of this run has IPv6 switched off. If your home network uses addresses that start with `10.9.0`, choose others.

Stop the program with Ctrl-C and look with `ip link show ghost0`: the interface is gone, together with its address and its route. It lives exactly as long as the descriptor. That is good news. A router that crashes leaves nothing behind.

> **On the bench:** Leave `ghost` running and ping `10.9.0.1` as well. The ping is answered, but the program prints nothing. That address belongs to the Pi itself, so the kernel answers and nothing goes out through `ghost0`.

## Who may do this?

Creating an interface changes the network of the machine, so it needs the capability `CAP_NET_ADMIN`. `sudo` has all capabilities. As in module 18, you can grant one alone:

```text
$ sudo setcap cap_net_admin+ep ./build/m19/ghost
```

The rules of module 18 hold here too: repeat it after each build, and it has no effect on a file in `/tmp`. Without the right, the Pi says `Operation not permitted` at the `ioctl`. Some systems refuse earlier, at the `open`. We use `sudo` in this module, because the `ip` commands need it anyway.

## An end can move into another room

A veth pair can have its ends in two namespaces. So can a TUN device: the interface moves, and the descriptor stays with your program.

```text
$ sudo ip link set tunL netns left
```

Now `left` sends into its interface `tunL`, and your program, outside, reads the packet. With a second TUN device in `right`, your program sits between two rooms. That is the place where a router belongs.

There are two surprises. A move takes away the address and switches the interface off, so set both **after** the move. And as long as an interface is off, `write` to its descriptor fails with `EIO`, "Input/output error". That is no reason to end the program. The cable is not plugged in, so this packet is lost.

> **Pi 4B limit:** Every packet costs two system calls and wakes your program at least once. In the practice house on a PC, a ping took about 0.04 ms through the kernel's router and about 0.2 ms through the one you will write in the lab. For a slow link that is fine. A Pi 4B that should fill its gigabit connector needs the kernel to do the work. So we write our own router to understand it, and use the kernel's for daily life.

> **Common mistake:** Reading only the first 20 bytes "to look at the header first" and the rest later. There is no later. The rest of that packet is thrown away, and the next `read` starts with the next packet.

## Check yourself

1. Your program calls `write` on a TUN descriptor with a ping request for the Pi's own address. Who answers, and how do you get the answer?

<details><summary>Answer</summary>The Pi's kernel. For it the packet came in from outside. The reply goes out through the interface, so you get it with <code>read</code>.</details>

2. `ghost` swaps sender and receiver, but it does not repair the checksum of the IP header. Why is that right?

<details><summary>Answer</summary>The checksum is a sum, and a sum does not depend on the order. The same four 16-bit numbers are in it, in other places.</details>

3. You forget `IFF_NO_PI`, and `Ipv4Header::parse` gets the packet. What happens?

<details><summary>Answer</summary>The first byte is 0, so the version is 0. <code>parse</code> throws <code>ParseError</code> for every packet.</details>

## Recap

- A TUN device is an interface whose other end is a descriptor: one `read` or `write`, one packet.
- TUN starts at the IP header, TAP at the Ethernet header. `IFF_NO_PI` keeps the packets free of extra bytes.
- The interface dies with its descriptor. It can move into another namespace while your program keeps the descriptor.

You now have the packets in your hands and know how to choose a direction. Two devices in your home do more than that: they learn while they work, each with a small table.
