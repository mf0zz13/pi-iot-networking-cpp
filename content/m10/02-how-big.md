# How big may a datagram be?

**Where we are.** Lesson 1 showed that a datagram arrives whole or not at all. In module 06 you learned that everything travels in frames, and that a frame has a limited size. Those two facts collide as soon as your message is bigger than a frame.

## Moving a wardrobe by post

Suppose the post accepts parcels of up to 30 kg, and you have a wardrobe of 80 kg. You can saw it into three pieces, send three parcels, and have it glued together at the other end. That works if all three arrive. If one is lost, the other two are firewood.

IP does the same with large datagrams. Your program does not notice, until pieces get lost.

> **Key term — MTU:** maximum transmission unit, the largest IP packet that a link carries in one frame. On Ethernet and on most Wi-Fi networks it is 1500 bytes.

> **Key term — fragmentation:** cutting one IP packet into several that fit. The receiving machine puts them together again and delivers the datagram only if **every** piece arrived.

## The arithmetic

The MTU includes the headers. This is the sum for IPv4, on a link with the usual MTU of 1500:

```text
 |<------------- MTU: 1500 bytes ------------->|
 +-----------+----------+----------------------+
 | IP header | UDP      | your data            |
 | 20        | 8        | up to 1472           |
 +-----------+----------+----------------------+
```

1500 − 20 − 8 = **1472**. With 1473 bytes, one frame is no longer enough. Another MTU moves the border: at 1400 it lies at 1372. IPv6 moves it too, because its header is longer.

There is a second limit. The length field in the IPv4 header has 16 bits, so a packet can have at most 65535 bytes. Without the two headers, 65507 remain. More than that is impossible with IPv4, whatever the MTU.

| Your data (IPv4, MTU 1500) | What happens |
|---|---|
| up to 1472 bytes | one frame |
| 1473 to 65507 bytes | cut into pieces, put together at the other end. This is the default, and a socket can forbid it |
| more than 65507 bytes | `sendto` fails with `EMSGSIZE`, "Message too long" |

## Why cutting is a bad idea

A lost piece ruins the whole datagram. Nobody sends the piece again, since UDP does not repeat anything. Suppose each frame is lost with a chance of 1 in 100, whatever happens to the others. A small datagram then arrives 99 times out of 100. The largest datagram, with 65507 bytes, needs 45 pieces. It arrives if all 45 survive, and 0.99 multiplied by itself 45 times is 0.64. More than a third are lost.

Some firewalls throw pieces away altogether. Only the first piece carries the port numbers, so a filter that looks at ports cannot judge the others. And on the way through the internet, some links have a smaller MTU than yours. A tunnel, for example, needs room for its own headers.

So the practical rule is: **keep a datagram at 1200 bytes or less** if it leaves your house, and at 1472 or less at home. If your message is bigger, use TCP. It cuts the data into pieces that fit, and it repeats the ones that were lost.

## See it in C++

This program sends datagrams of six sizes. Each size goes out twice: once normally, and once with the instruction not to cut it.

```cpp
// How big may a datagram be?
//   how_big ADDRESS [PORT]       nobody has to listen there; we only look at the sending side
// Every size is sent twice: normally, and with "do not cut this into pieces".
#include <netinet/in.h>
#include <sys/socket.h>

#include <cerrno>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>

#include "nk/address.hpp"
#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

std::string try_to_send(const nk::SocketAddress& to, std::size_t size, bool may_be_cut) {
  const nk::UniqueFd fd(::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0));
  if (!fd) nk::throw_errno("socket");
  // WANT: cut what is too big. PROBE: never cut, and refuse what is bigger than the link's MTU.
  const int mode = may_be_cut ? IP_PMTUDISC_WANT : IP_PMTUDISC_PROBE;
  if (::setsockopt(fd.get(), IPPROTO_IP, IP_MTU_DISCOVER, &mode, sizeof mode) < 0) {
    nk::throw_errno("IP_MTU_DISCOVER");
  }
  const nk::Bytes data(size, 'x');
  if (::sendto(fd.get(), data.data(), data.size(), 0, to.data(), to.length) < 0) {
    return std::strerror(errno);
  }
  return "sent";
}

int main(int argc, char** argv) {
  if (argc < 2) {
    std::cerr << "usage: how_big ADDRESS [PORT]\n";
    return 2;
  }
  try {
    const auto port = static_cast<std::uint16_t>(argc > 2 ? std::stoi(argv[2]) : 7050);
    const nk::SocketAddress to = nk::resolve(argv[1], port, SOCK_DGRAM).front();
    for (const std::size_t size : {40, 1472, 1473, 4000, 65507, 65508}) {
      std::cout << size << " bytes: " << try_to_send(to, size, true)
                << "  |  in one piece: " << try_to_send(to, size, false) << "\n";
    }
  } catch (const std::exception& problem) {
    std::cerr << "how_big: " << problem.what() << "\n";
    return 1;
  }
}
```

- `IP_MTU_DISCOVER` is a socket option on the level of IP. It decides what happens to a datagram that is too big for one frame. `IP_PMTUDISC_WANT` means "cut it", and is the normal default on Linux. `IP_PMTUDISC_PROBE` means "never cut": the kernel refuses a datagram that is bigger than the MTU of the interface.
- `try_to_send` returns the text of the error instead of throwing. Here, failure is the result we want to see.
- Nobody listens on port 7050 of the destination. For this experiment it does not matter.

## Run it

First to the Pi itself, then to a real neighbour. Use an address in your own network, such as your laptop's or your router's.

```text
pi@sentinel:~/course/code $ ./build/m10/how_big 127.0.0.1
40 bytes: sent  |  in one piece: sent
1472 bytes: sent  |  in one piece: sent
1473 bytes: sent  |  in one piece: sent
4000 bytes: sent  |  in one piece: sent
65507 bytes: sent  |  in one piece: sent
65508 bytes: Message too long  |  in one piece: Message too long
pi@sentinel:~/course/code $ ./build/m10/how_big 192.168.1.23
40 bytes: sent  |  in one piece: sent
1472 bytes: sent  |  in one piece: sent
1473 bytes: sent  |  in one piece: Message too long
4000 bytes: sent  |  in one piece: Message too long
65507 bytes: sent  |  in one piece: Message too long
65508 bytes: Message too long  |  in one piece: Message too long
```

(These runs come from the practice network that stands in for your home network in this course.)

The loopback interface has an MTU of 65536, so everything fits. That is a trap. **A test on one machine never shows you this problem.** The practice network has an MTU of 1500, and there the border lies exactly between 1472 and 1473.

You can watch the cutting. Record in one session while you run the program in another:

```text
pi@sentinel:~ $ sudo tcpdump -n -t -i eth0 ip proto 17
IP 192.168.1.50.32768 > 192.168.1.23.7050: UDP, length 1472
IP 192.168.1.50.55109 > 192.168.1.23.7050: UDP, length 1473
IP 192.168.1.50 > 192.168.1.23: ip-proto-17
IP 192.168.1.50.38973 > 192.168.1.23.7050: UDP, length 4000
IP 192.168.1.50 > 192.168.1.23: ip-proto-17
IP 192.168.1.50 > 192.168.1.23: ip-proto-17
```

(A part of the recording. Use `wlan0` if your Pi is on Wi-Fi.) Protocol 17 is UDP. The datagram with 1473 bytes needed a second frame for its last byte, and that frame shows no port numbers. The one with 4000 bytes needed three.

> **Common mistake:** Filtering with `tcpdump port 7050` when you look for lost data. The later pieces have no port number, so this filter hides them. Filter by protocol or by address.

> **Pi 4B limit:** `cat /sys/class/net/eth0/mtu` shows 1500, and the same is true for `wlan0`. Some networks use "jumbo frames" with 9000 bytes. Do not build on them: the Pi has two interfaces, and a device that you ship will meet networks you have never seen. Our messages in this module have at most 43 bytes, and that is on purpose.

> **On the bench:** Let `how_big` send to your laptop over Wi-Fi and then over a cable. The sizes are the same. The MTU belongs to the network and not to the speed.

## Check yourself

1. Your telemetry message has 1400 bytes, and a colleague adds a field of 100 bytes. Every test on the Pi still passes. What do you say?

<details><summary>Answer</summary>1500 bytes of data are more than 1472. On a network with an MTU of 1500, each message now needs two frames, and is lost if either is lost. The tests ran over loopback, where the MTU is 65536.</details>

2. A datagram of 3000 bytes is cut into three pieces. The second is lost. What does `recvfrom` return?

<details><summary>Answer</summary>Nothing. The kernel waits for the missing piece for a while and then throws the others away. The program is never told.</details>

3. Why does TCP have no such limit for your messages?

<details><summary>Answer</summary>TCP carries a stream and has no messages to keep whole. It cuts the stream into segments that fit into one frame, and repeats a lost segment by itself.</details>

## Recap

- With IPv4 and an MTU of 1500, 1472 bytes of data fit into one frame. The absolute maximum with IPv4 is 65507.
- Bigger datagrams are cut, and one lost piece loses the whole datagram.
- Loopback hides the problem, so calculate the size, and keep it small.

You have now read the word "lost" many times. The next lesson makes it happen in front of you.
