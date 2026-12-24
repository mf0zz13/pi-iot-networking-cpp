# Two tables that learn: the switch and NAT

**Where we are.** The routing table from lesson 2 is filled in by people or by DHCP. Your home router case holds two more tables, and nobody fills those in. The switch learns where each device is. NAT learns who has asked for something. In module 06 you saw what both of them achieve. Now you see how.

## The switch: remember who called from where

You work at the front desk of a new hotel, and nobody gave you a list of guests. A call comes in from room 12: "This is Maria." You write down: Maria, room 12. When somebody asks for Maria later, you know where to ring. If somebody asks for a guest you have never heard of, you ring all the rooms.

> **Key term — Learning switch:** a device that notes for every frame through which connector its **sender** came in, and sends each frame to the connector where its **receiver** was last heard. If it does not know the receiver, it sends the frame out everywhere except where it came from. That is called **flooding**.

There are two steps with two different addresses: learn from the sender, decide by the receiver. `demos/switch_story.cpp` plays it with five frames:

```cpp
// A switch with four connectors, played with five frames. It starts knowing nothing.
#include <iostream>
#include <map>
#include <string>
#include <vector>

#include "nk/packet.hpp"

struct Arrival {
  int connector;          // where the frame came in
  const char* from;       // the names stand for the MAC addresses below
  const char* to;
};

int main() {
  const std::map<std::string, nk::MacAddr> mac{
      {"pi", *nk::MacAddr::parse("dc:a6:32:4b:07:1e")},
      {"laptop", *nk::MacAddr::parse("a4:c3:f0:5d:88:21")},
      {"router", *nk::MacAddr::parse("3c:84:6a:10:22:01")},
      {"everybody", *nk::MacAddr::parse("ff:ff:ff:ff:ff:ff")},
  };
  const std::vector<Arrival> arrivals{
      {1, "pi", "laptop"},      // nobody knows yet where the laptop is
      {2, "laptop", "pi"},      // the answer
      {1, "pi", "laptop"},      // the same as the first
      {3, "router", "everybody"},
      {4, "laptop", "router"},  // somebody has moved the laptop's cable
  };

  std::map<nk::MacAddr, int> table;   // who was last heard on which connector
  for (const Arrival& frame : arrivals) {
    std::cout << frame.from << " > " << frame.to << ", in at " << frame.connector << ": ";

    table[mac.at(frame.from)] = frame.connector;   // learn from the SENDER

    const auto known = table.find(mac.at(frame.to));   // decide by the RECEIVER
    if (known != table.end()) {
      std::cout << "out at " << known->second << " only\n";
      continue;
    }
    std::cout << "out at";
    for (int connector = 1; connector <= 4; ++connector) {
      if (connector != frame.connector) std::cout << " " << connector;
    }
    std::cout << " (don't know)\n";
  }
  std::cout << "the laptop is at connector " << table.at(mac.at("laptop")) << "\n";
}
```

```text
$ /tmp/switch_story
pi > laptop, in at 1: out at 2 3 4 (don't know)
laptop > pi, in at 2: out at 1 only
pi > laptop, in at 1: out at 2 only
router > everybody, in at 3: out at 1 2 4 (don't know)
laptop > router, in at 4: out at 3 only
the laptop is at connector 4
```

The first frame goes everywhere. The answer to it is enough for the switch to know both ends. In the last frame the laptop is on another connector, and its first word from there corrects the table.

The broadcast address `ff:ff:ff:ff:ff:ff` is never in the table, since nobody sends **from** it. So broadcasts are flooded without a special rule. That holds only as long as nobody invents a frame with such a sender.

A real switch needs three more rules, and you will write them in the lab:

| Problem | Rule |
|---|---|
| a device is switched off or moves without a word | entries grow old; after 5 minutes of silence they no longer count |
| a frame claims a group address as its sender | never learn it: the lowest bit of the first byte marks a group |
| somebody floods you with invented senders | the table has a fixed limit; if it is full of fresh entries, new ones are not learned |

If the switch does not know, it floods. That costs time, but it is never wrong. So "don't learn" is always the safe choice.

## NAT: one address for many

In the recording in module 06, the Pi and the laptop both used port 40000, and one of them left the router with another port. The table behind that is **NAT**.

> **Key term — NAT table:** pairs of an inside endpoint (address and port) and a public port. A packet that goes out makes an entry, or uses the one it has. A packet that comes in is looked up by its public port. If there is no entry, it is dropped.

The same inside endpoint must get the same public port every time. Otherwise a TCP connection would change its port halfway through, and the server would see a stranger.

The table is the easy half. The packet must be changed too: the address in the IP header, the port in the TCP or UDP header, and every checksum that covers them. The IP checksum covers only the IP header. The checksum of UDP and TCP covers the port, the data **and the IP addresses**. So one new address touches two checksums. `demos/nat_by_hand.cpp` does it for UDP, in memory and without a network:

```cpp
// What a home router does to a UDP packet on its way out, and to the answer on its way in.
// No network needed: the packets are built, changed and checked in memory.
#include <cstdint>
#include <iostream>
#include <map>
#include <string>

#include "nk/bytes.hpp"
#include "nk/ipv4.hpp"
#include "nk/packet.hpp"

struct Endpoint {
  std::uint32_t ip;
  std::uint16_t port;
};

constexpr std::size_t kIpSum = 10, kSender = 12, kReceiver = 16;   // offsets in the IP header
constexpr std::size_t kUdp = 20, kSenderPort = 20, kReceiverPort = 22, kUdpSum = 26;

std::uint16_t get16(const nk::Bytes& p, std::size_t at) {
  return static_cast<std::uint16_t>(p[at] << 8 | p[at + 1]);
}
void put16(nk::Bytes& p, std::size_t at, std::uint16_t v) {
  p[at] = static_cast<std::uint8_t>(v >> 8);
  p[at + 1] = static_cast<std::uint8_t>(v & 0xFF);
}

// Repairs a checksum after one 16-bit number that it covers went from `before` to `after`.
void repair(nk::Bytes& p, std::size_t checksum_at, std::uint16_t before, std::uint16_t after) {
  std::uint32_t sum = (~get16(p, checksum_at) & 0xFFFF) + (~before & 0xFFFF) + after;
  while (sum > 0xFFFF) sum = (sum & 0xFFFF) + (sum >> 16);
  put16(p, checksum_at, static_cast<std::uint16_t>(~sum));
}

// The addresses are covered by TWO checksums: that of the IP header and that of UDP, which adds
// the addresses in so that a misdelivered datagram is noticed. The port is only in the second.
void rewrite(nk::Bytes& p, std::size_t ip_at, std::size_t port_at, Endpoint to) {
  const std::uint16_t new_ip[] = {static_cast<std::uint16_t>(to.ip >> 16),
                                  static_cast<std::uint16_t>(to.ip & 0xFFFF)};
  for (std::size_t half = 0; half < 2; ++half) {
    const std::size_t at = ip_at + 2 * half;
    repair(p, kIpSum, get16(p, at), new_ip[half]);
    repair(p, kUdpSum, get16(p, at), new_ip[half]);
    put16(p, at, new_ip[half]);
  }
  repair(p, kUdpSum, get16(p, port_at), to.port);
  put16(p, port_at, to.port);
}

// 0 if the UDP checksum is right. The sum covers addresses, protocol, length, then the datagram.
std::uint16_t udp_check(const nk::Bytes& p) {
  const nk::ByteView view(p);
  const auto length = static_cast<std::uint16_t>(p.size() - kUdp);
  return nk::internet_checksum(
      nk::ByteWriter().bytes(view.subspan(kSender, 8)).u16(17).u16(length).bytes(view.subspan(kUdp)).take());
}

nk::Bytes udp_packet(Endpoint from, Endpoint to, std::string_view text) {
  const auto udp_length = static_cast<std::uint16_t>(8 + text.size());
  nk::Bytes p = nk::ByteWriter()
                    .u8(0x45).u8(0).u16(static_cast<std::uint16_t>(20 + udp_length))
                    .u16(1).u16(0x4000).u8(64).u8(17).u16(0).u32(from.ip).u32(to.ip)
                    .u16(from.port).u16(to.port).u16(udp_length).u16(0).text(text).take();
  put16(p, kIpSum, nk::internet_checksum(nk::ByteView(p).first(20)));
  put16(p, kUdpSum, udp_check(p));
  return p;
}

void show(const std::string& where, const nk::Bytes& p) {
  // describe_frame wants an Ethernet frame, so we put an empty frame header in front.
  const nk::Bytes frame = nk::ByteWriter().bytes(nk::Bytes(12)).u16(0x0800).bytes(p).take();
  const bool intact = nk::internet_checksum(nk::ByteView(p).first(20)) == 0 && udp_check(p) == 0;
  std::cout << where << nk::describe_frame(frame) << (intact ? "  checksums ok" : "  DAMAGED") << "\n";
}

int main() {
  const Endpoint pi{nk::Ipv4Addr::parse("192.168.1.50")->value, 40000};
  const Endpoint laptop{nk::Ipv4Addr::parse("192.168.1.23")->value, 40000};
  const Endpoint server{nk::Ipv4Addr::parse("203.0.113.10")->value, 9001};
  const std::uint32_t public_ip = nk::Ipv4Addr::parse("198.51.100.7")->value;

  std::map<std::uint16_t, Endpoint> table;   // public port -> who is behind it
  std::uint16_t next_port = 61000;

  for (const Endpoint& inside : {pi, laptop}) {
    nk::Bytes packet = udp_packet(inside, server, "temp=21.50\n");
    show("inside   ", packet);
    table[next_port] = inside;
    rewrite(packet, kSender, kSenderPort, {public_ip, next_port++});
    show("outside  ", packet);
  }

  nk::Bytes answer = udp_packet(server, {public_ip, 61001}, "ok\n");
  show("answer   ", answer);
  rewrite(answer, kReceiver, kReceiverPort, table.at(61001));
  show("inside   ", answer);

  const nk::Bytes stranger = udp_packet(server, {public_ip, 61002}, "hello?\n");
  show("stranger ", stranger);
  std::cout << (table.contains(61002) ? "delivered\n" : "nobody asked: dropped\n");
}
```

- `repair` is the rule from lesson 2, now for any 16-bit number: take the old one out, put the new one in. The text in the packet is never read, however long it is.
- An IPv4 address is two 16-bit numbers. Each half goes into both checksums. The port goes only into the second.
- `udp_check` computes the UDP checksum the long way, as module 18 taught it. It is our judge: it knows nothing about `repair`.
- This program counts its public ports from 61000. Any range that nobody else on the router uses will do.

## Run it

```text
$ g++ -std=c++20 -Wall -Wextra -Wpedantic -I netkit/include \
    m19-pi-router/demos/nat_by_hand.cpp -o /tmp/nat_by_hand
$ /tmp/nat_by_hand
inside   UDP 192.168.1.50:40000 > 203.0.113.10:9001 11 bytes  checksums ok
outside  UDP 198.51.100.7:61000 > 203.0.113.10:9001 11 bytes  checksums ok
inside   UDP 192.168.1.23:40000 > 203.0.113.10:9001 11 bytes  checksums ok
outside  UDP 198.51.100.7:61001 > 203.0.113.10:9001 11 bytes  checksums ok
answer   UDP 203.0.113.10:9001 > 198.51.100.7:61001 3 bytes  checksums ok
inside   UDP 203.0.113.10:9001 > 192.168.1.23:40000 3 bytes  checksums ok
stranger UDP 203.0.113.10:9001 > 198.51.100.7:61002 7 bytes  checksums ok
nobody asked: dropped
```

Compile `switch_story.cpp` in the same way. On the way out the **sender** is replaced, on the way in the **receiver**. The server never learns that 192.168.1.23 exists. The last packet is from the same server as before, and it is dropped nevertheless: nobody inside owns port 61002.

## What a small table cannot do

Our table, in the demo and in the lab, has limits that you should know:

- **It never forgets.** A public port is handed out once and never again. After some 25000 different endpoints a router that starts at 40000 has no ports left. Real gateways delete an entry when it has been quiet for a while. That is why a device behind NAT must say something now and then, even if it has nothing to say. You know the heartbeats from module 14; this is one more reason for them.
- **It looks only at the public port.** Any stranger who sends to a port that is in use gets through to that device. The Linux kernel is stricter and also checks who the sender is.
- **TCP and UDP number their ports separately.** TCP port 40000 and UDP port 40000 are two different things, so you need a table for each.

> **Common mistake:** Believing that NAT protects the network. It drops packets that match no entry, because it cannot know where to deliver them. That is a side effect. In lesson 5 you write a rule that says "drop" and means it.

> **Pi 4B limit:** Both tables live in RAM and are lost at a restart. On this board that is a good decision. Entries change with every new device and connection, and a table on the microSD card would wear it out for nothing. The switch learns again within seconds; open connections through NAT break and must be opened again.

> **On the bench:** Run `ip neigh` on the Pi. This table learns as well: it maps IP addresses to MAC addresses and forgets entries that were not confirmed. Compare it with the table of the switch. Which question does each of them answer?

## Check yourself

1. A switch has just been turned on. The laptop sends a frame to the printer, and the printer does not answer. What does the switch know now?

<details><summary>Answer</summary>Only where the laptop is. It learns from senders, and the printer has sent nothing.</details>

2. Two programs on the same Pi talk to the same server. How many entries does NAT need?

<details><summary>Answer</summary>Two. The programs have different ports, so they are different inside endpoints.</details>

3. After `rewrite`, why must the port be repaired in one checksum and the address in two?

<details><summary>Answer</summary>The IP checksum covers the IP header only, and the port is not in there. The UDP checksum covers the UDP part and, in addition, both IP addresses.</details>

## Recap

- A switch learns from the sender of each frame and decides by the receiver. If it doesn't know, it floods.
- NAT gives each inside endpoint one public port, and uses the table to bring the answers back.
- Tables that strangers can fill need a limit, and entries need an age.

You know all the parts of the box at home. In the next lesson your Pi becomes that box.
