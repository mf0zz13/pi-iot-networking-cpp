# Which way, and for how long? Routes and TTL

**Where we are.** In lesson 1 the room `mid` started to forward packets. For every packet it answers two questions: "through which interface?" and "may this packet travel on at all?" You know the material already: `Cidr::contains` from module 06, and from module 18 the IPv4 header with its `ttl` field and its checksum. There you read them. A router has to act on them.

## The most exact sign wins

You drive to a small village. One sign at the crossroads says "all directions: left". Another says "region North: right". A third says "village: straight on". All three are true for you. You follow the one that is most exact.

A router does the same with its **routing table**, a list of networks with a direction for each:

> **Key term — Longest-prefix match:** of all routes that contain the address, take the one with the longest prefix. The prefix length counts the bits that are fixed. The more bits are fixed, the smaller the network, and the more exact the sign.

The default route `0.0.0.0/0` has no fixed bits, so it contains every address. It also has the shortest prefix, so it wins only if nothing else fits. It needs no special treatment.

The **order** of the list plays no part. That is different from many lists you know, such as the `if … else if` chain in a program.

## See it in C++

`demos/which_way.cpp` shows the winner and also those who lost. The table could be from a Pi with several networks behind it:

```cpp
// Shows how a router chooses among the routes that fit: the longest prefix wins.
//   which_way ADDRESS...
#include <algorithm>
#include <iostream>
#include <string>
#include <vector>

#include "nk/ipv4.hpp"

struct Direction {
  std::string network;
  std::string way;
};

int main(int argc, char** argv) {
  // The table of a Pi with a cable, Wi-Fi and one special case.
  const std::vector<Direction> table{
      {"0.0.0.0/0", "wlan0, to the home router"},
      {"192.168.1.0/24", "wlan0, directly"},
      {"192.168.50.0/24", "eth0, directly"},
      {"10.0.0.0/8", "eth0, by way of 192.168.50.10"},
      {"10.2.0.0/16", "eth0, by way of 192.168.50.20"},
  };

  for (int i = 1; i < argc; ++i) {
    const auto address = nk::Ipv4Addr::parse(argv[i]);
    if (!address) {
      std::cerr << argv[i] << " is not an IPv4 address\n";
      return 2;
    }
    std::cout << argv[i] << "\n";

    struct Match {
      unsigned prefix;
      const Direction* direction;
    };
    std::vector<Match> matches;
    for (const Direction& direction : table) {
      const auto network = nk::Cidr::parse(direction.network);
      if (network && network->contains(*address)) matches.push_back({network->prefix, &direction});
    }

    // Longest prefix first, so that the winner is on top and we can also see who lost.
    std::sort(matches.begin(), matches.end(),
              [](const Match& a, const Match& b) { return a.prefix > b.prefix; });
    for (std::size_t n = 0; n < matches.size(); ++n) {
      std::cout << (n == 0 ? "  take   " : "  also   ") << matches[n].direction->network << "  "
                << matches[n].direction->way << "\n";
    }
  }
}
```

Every route is asked with `contains`. Those that fit are sorted by prefix, longest first. A real router does not sort for each packet, because it needs only the winner. In the lab you will find it in one pass.

## Run it

```text
$ ./build/m19/which_way 10.2.0.7 192.168.50.10 1.1.1.1
10.2.0.7
  take   10.2.0.0/16  eth0, by way of 192.168.50.20
  also   10.0.0.0/8  eth0, by way of 192.168.50.10
  also   0.0.0.0/0  wlan0, to the home router
192.168.50.10
  take   192.168.50.0/24  eth0, directly
  also   0.0.0.0/0  wlan0, to the home router
1.1.1.1
  take   0.0.0.0/0  wlan0, to the home router
```

The default route stands first in the list and still comes last. You can ask the kernel the same question. In the house from lesson 1 (`sudo bash m19-pi-router/demos/rooms.sh kernel`):

```text
$ ip netns exec mid ip route get 10.2.0.77
10.2.0.77 dev toright src 10.2.0.1 uid 0
```

Put `sudo` in front, as with every `ip netns exec`. From here on I leave it out to keep the lines short. The answer has more than the interface: `src` is the address `mid` itself would use as the sender.

> **On the bench:** Run `ip route get 1.1.1.1` and `ip route get 192.168.1.1` on the real Pi. Which interface wins? What changes if you pull or plug the Ethernet cable?

## A packet that never arrives

Tables are written by people, and people make mistakes. Let us make one. `mid` believes that 10.9.0.0/16 is behind `left`. `left` knows nothing about it and sends it to its default gateway, which is `mid`:

```text
$ ip netns exec left sysctl -w net.ipv4.ip_forward=1
$ ip netns exec mid ip route add 10.9.0.0/16 via 10.1.0.2
```

(`mid` also needs `ip_forward` at 1, as in lesson 1.) Now one ping from `right`, while `tcpdump -v` in `mid` records the cable to `left`:

```text
$ ip netns exec right ping -c 1 10.9.0.1
From 10.1.0.2 icmp_seq=1 Time to live exceeded
```

The recorder saw this one packet **63 times**. The TTL in the recording begins with 63, 62, 61 and ends with 3, 2, 1. The two machines passed it back and forth until something stopped them. That something is one byte in the IPv4 header.

> **Key term — TTL, time to live:** the counter in byte 8 of the IPv4 header. The sender sets it, Linux to 64. Every router lowers it by one. A router that receives a packet with TTL 1 may not send it on. It drops the packet and tells the sender with an ICMP message of type 11, "time to live exceeded". (If it has no route, it sends the type 3 from module 18, this time with code 0: "network unreachable".)

Without this counter the packet would still be running, and so would every other packet that ever took this wrong turn. "Time" is an old name; what is counted is hops.

A host lowers nothing when it receives a packet that is meant for itself. So TTL 1 is enough to reach a neighbour, and TTL 2 is enough for one router:

```text
$ ip netns exec left ping -c 1 -t 1 10.2.0.2
From 10.1.0.1 icmp_seq=1 Time to live exceeded
$ ip netns exec left ping -c 1 -t 2 10.2.0.2
64 bytes from 10.2.0.2: icmp_seq=1 ttl=63 time=0.039 ms
```

`-t` sets the TTL of the question. Look at who complains: 10.1.0.1, the router. If you send packets with TTL 1, 2, 3 and so on, you learn the address of each router on the way. The well-known tool `traceroute` does exactly that.

## Lower the TTL, and then?

The header checksum from module 18 covers the whole IPv4 header: 20 bytes, or more with options. The TTL is byte 8 of that header, so it is covered. If you change it, the checksum no longer fits, and the next machine drops the packet. So a router must repair the checksum. The obvious way is to compute it again. `demos/one_less.cpp` tries that with the header from module 06, first healthy, then with one damaged bit. 0000 means "intact":

```text
$ ./build/m19/one_less
a healthy header
  as it arrived                     0000
  TTL lowered, nothing else         0100
  TTL lowered, checksum recomputed  0000
a header that was damaged on the way
  as it arrived                     fffe
  TTL lowered, checksum recomputed  0000
```

The last line is a trap. The damaged packet left our router with a perfect checksum. One bit of the receiver's address is wrong, and from now on nobody can notice. A new checksum always fits, even around rubbish.

The better way is to **adjust** the old checksum by exactly what we changed. In this header the TTL 64 and the protocol 6 share one 16-bit number:

```text
 bytes 8, 9     before 40 06     after 3f 06
 the sum of all numbers gets smaller by 0x0100
 the checksum is the sum with all bits flipped,
 so it gets larger by 0x0100:  a46c -> a56c
```

If the addition grows out of 16 bits, the carry comes back in at the bottom, as in module 18. In general, with `~` for "flip all 16 bits":

```text
 new checksum = ~( ~old checksum + ~before + after )
```

Read it in three steps:

1. The checksum is the sum with all bits flipped. So `~old checksum` is the old **sum**.
2. Adding `~before` takes the old number out of that sum.
3. Adding `after` puts the new number in. Flip the result, and you have the new checksum.

Step 2 needs a reason. Where `x` has a 1, `~x` has a 0, and the other way round. So `x + ~x` is always `ffff`. And in this addition `ffff` counts as nothing. Try it: `1234 + ffff = 11233`, the carry comes back in, and you have `1234` again. So whoever adds `~x` cancels an `x` that was added before. That is what "minus" means here.

> **Key term — One's complement:** this arithmetic with 16 bits, in which a carry comes back in at the bottom and `~x` is minus `x`. It is not the two's complement of module 04, where minus `x` is `~x + 1`.

With the numbers from above:

```text
   ~a46c = 5b93     the old sum
 + ~4006 = bff9     take 4006 out
 +         3f06     put 3f06 in
         = 15a92    carry back in: 5a93
   ~5a93 = a56c     the new checksum
```

In C++ there is one trap. `~` turns a `uint16_t` into an `int` first and flips 32 bits, not 16. Cut the result back with `& 0xFFFF` each time.

If the header was damaged before, it is still wrong by the same amount afterwards, and the next machine will see it.

> **Common mistake:** Writing `checksum + 0x0100` and forgetting the carry. Test it with a checksum such as `ff80`. The sum is `10080`, the carry goes back in, and the result is `0081`.

> **Pi 4B limit:** Adjusting touches two numbers instead of ten, whatever the length of the header. On a Pi that forwards tens of thousands of small packets per second, the kernel saves this work each time. It uses the same trick.

## Check yourself

1. A table holds `10.0.0.0/8 → A`, `0.0.0.0/0 → B` and `10.1.2.0/24 → C`. Where do 10.1.3.4 and 11.0.0.1 go?

<details><summary>Answer</summary>10.1.3.4 goes to A: it is not in 10.1.2.0/24, and /8 is longer than /0. 11.0.0.1 goes to B.</details>

2. A server sends with TTL 64. Your Pi shows `ttl=55` in the ping answer. How many routers are between them?

<details><summary>Answer</summary>Nine. Each one lowered the TTL by one, and the Pi itself lowers nothing.</details>

3. Why may a router not send a packet on with TTL 0 and leave the dropping to the next one?

<details><summary>Answer</summary>It would work only if the next one does its duty. The rule is that a router which finds no hops left drops the packet itself, so that a single router in the loop is enough to end it.</details>

## Recap

- Of all routes that contain the address, the one with the longest prefix wins. The order of the table does not matter.
- Every router lowers the TTL by one. At TTL 1 it drops the packet and tells the sender.
- Adjust the header checksum by the difference. Computing a new one would hide damage.

These are the decisions. But so far the kernel makes them, and your program never sees a packet that is only passing through. For that you need an interface whose cable ends in your own code.
