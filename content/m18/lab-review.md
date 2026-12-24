# Lab walkthrough: from bytes to names

Compare this with your own version. Yours may look different and be right. Spend your time on the wrong versions: each one works with most packets, and each one is caught by one particular test.

## TODO 1: a MAC address, strictly

```cpp
  static std::optional<MacAddr> parse(std::string_view text) {
    if (text.size() != 17) return std::nullopt;
    MacAddr mac;
    for (std::size_t i = 0; i < 6; ++i) {
      const char* start = text.data() + i * 3;
      if (i > 0 && start[-1] != ':') return std::nullopt;
      const auto [end, error] = std::from_chars(start, start + 2, mac.bytes[i], 16);
      if (error != std::errc{} || end != start + 2) return std::nullopt;
    }
    return mac;
  }
```

After the length check, every index in the loop is safe, `start[-1]` included. `from_chars` writes straight into the byte of the array.

**A wrong version:** checking only `error`. `from_chars` is content with one digit and stops at the first character that does not fit. The test shows it:

```text
  FAIL  TODO 1: MacAddr::parse refuses everything else
        accepted "dc:a6:32:4b:07:1g"
```

You met this rule in module 06: the whole text or nothing.

The result is an `optional`. An address that a person has typed wrongly is a normal event. A damaged packet throws `ParseError`. The same course, two situations, two tools.

## TODO 2: Ethernet

```cpp
  static EthernetHeader parse(ByteReader& in) {
    EthernetHeader h;
    for (auto& byte : h.dst.bytes) byte = in.u8();
    for (auto& byte : h.src.bytes) byte = in.u8();
    h.ether_type = in.u16();
    return h;
  }
```

`auto& byte` with the `&` is essential. Without it, the loop fills copies, and the address stays zero.

There is no length check here, and none is missing. `ByteReader` throws if fewer than 14 bytes are there.

## TODO 3: IPv4

```cpp
  static Ipv4Header parse(ByteReader& in) {
    Ipv4Header h;
    const std::uint8_t version_ihl = in.u8();
    if (version_ihl >> 4 != 4) throw ParseError("IPv4: version is not 4");
    h.ihl = version_ihl & 0x0F;
    if (h.ihl < 5) throw ParseError("IPv4: header shorter than 20 bytes");
    h.tos = in.u8();
    h.total_length = in.u16();
    h.id = in.u16();
    const std::uint16_t fragment = in.u16();
    h.dont_fragment = fragment & 0x4000;
    h.more_fragments = fragment & 0x2000;
    h.fragment_offset = static_cast<std::uint16_t>((fragment & 0x1FFF) * 8);
    h.ttl = in.u8();
    h.protocol = in.u8();
    h.checksum = in.u16();
    h.src = Ipv4Addr{in.u32()};
    h.dst = Ipv4Addr{in.u32()};
    in.bytes(h.header_length() - 20);  // skip options, if any
    // Check before anyone calls payload_length(): a small total_length would wrap around to a
    // huge number, and a large one would point past the end of what we captured.
    if (h.total_length < h.header_length()) throw ParseError("IPv4: total length is inside the header");
    if (h.payload_length() > in.remaining()) throw ParseError("IPv4: packet is cut short");
    return h;
  }
```

The function has three parts: the fields in the order of the table, the options, then the lengths. Each subtraction stands behind the check that makes it safe. `header_length() - 20` is safe because `ihl` is at least 5. `payload_length()` is safe because `total_length` is at least the header length.

The last check compares with `in.remaining()`, and it uses `>`, not `!=`. More bytes than the packet needs are padding, and that is allowed.

**Wrong version 1: the factor 8 is forgotten.** Then all packets without fragments work, and those are nearly all packets you will ever see:

```text
  FAIL  TODO 3: Ipv4Header, fragments count in bytes
        test_packet.cpp:86: ip.fragment_offset was 185, expected 1480
```

**Wrong version 2: the options are not skipped.** The reader then stands at byte 20 instead of 24:

```text
  FAIL  TODO 3: Ipv4Header skips options
        test_packet.cpp:97: position was 20, expected 24
```

**A version that is right by luck.** Leave out the check "total length is inside the header", and all 17 tests still pass. Why? The subtraction wraps round to a gigantic number, and the next line finds that this is more than `in.remaining()`. So the code is safe, but only as long as nobody changes the order of the lines or calculates with `payload_length()` in between. The canonical version writes the check down, so that the reader does not need to know the trick.

## TODO 4: TCP

```cpp
  static TcpHeader parse(ByteReader& in) {
    TcpHeader h;
    h.src_port = in.u16();
    h.dst_port = in.u16();
    h.seq = in.u32();
    h.ack = in.u32();
    h.data_offset = in.u8() >> 4;
    if (h.data_offset < 5) throw ParseError("TCP: header shorter than 20 bytes");
    h.flags = in.u8();
    h.window = in.u16();
    h.checksum = in.u16();
    h.urgent = in.u16();
    in.bytes(h.data_offset * std::size_t{4} - 20);  // skip options; throws if they are not there
    return h;
  }
```

**A wrong version:** `in.u8() & 0x0F`, copied from IPv4. The low half is 0 in normal segments, so the parser refuses every TCP segment:

```text
  FAIL  TODO 4: TcpHeader, fields and options
        unexpected exception: TCP: header shorter than 20 bytes
```

This mistake is loud, and that is a gift. The check that was written against strangers has found our own bug.

There is no length of the data in a TCP header. The data is whatever is left of the IPv4 payload. That is why TODO 8 has to be careful.

## TODO 5: UDP

```cpp
  static UdpHeader parse(ByteReader& in) {
    UdpHeader h;
    h.src_port = in.u16();
    h.dst_port = in.u16();
    h.length = in.u16();
    h.checksum = in.u16();
    if (h.length < 8) throw ParseError("UDP: length is inside the header");
    if (h.length - 8u > in.remaining()) throw ParseError("UDP: datagram is cut short");
    return h;
  }
```

`h.length - 8u` is written behind the check for 8. The `u` keeps the calculation unsigned, like `in.remaining()` on the other side.

## TODO 6: the checksum

```cpp
inline std::uint16_t internet_checksum(ByteView data) {
  std::uint64_t sum = 0;  // wide enough that the carries of any buffer we can hold fit
  for (std::size_t i = 0; i + 1 < data.size(); i += 2) sum += (data[i] << 8) | data[i + 1];
  if (data.size() % 2 == 1) sum += data.back() << 8;  // odd length: pretend a 0 byte follows
  while (sum > 0xFFFF) sum = (sum & 0xFFFF) + (sum >> 16);
  return static_cast<std::uint16_t>(~sum);
}
```

The condition `i + 1 < data.size()` looks strange next to the usual `i < data.size()`. It asks: is there a complete pair? With `data.size() - 1` on the right side, an empty view would wrap round.

**Wrong version 1: folding with `if` instead of `while`.** Only one of the checks in the lab notices it:

```text
  FAIL  TODO 6: internet_checksum, odd lengths and many carries
        test_packet.cpp:160: internet_checksum(Bytes{0xff, 0xff, 0xff,
            0xff, 0x00, 0x01}) was 65535, expected 65534
```

(The message is one long line, broken here.) A normal ping would have passed.

**Wrong version 2: the odd byte goes into the low half.** `sum += data.back()` treats it as if a 0 came *before* it. The rule says that the 0 comes after it.

## TODO 7: a ping

```cpp
inline Bytes build_icmp_echo(std::uint16_t id, std::uint16_t seq, ByteView payload) {
  auto build = [&](std::uint16_t checksum) {
    ByteWriter out;
    out.u8(IcmpHeader::kEchoRequest).u8(0).u16(checksum).u16(id).u16(seq).bytes(payload);
    return out.take();
  };
  return build(internet_checksum(build(0)));
}
```

Read the last line from the inside out: build with 0, compute, build again. The message is tiny, so building it twice costs nothing. Writing two bytes into the finished message at positions 2 and 3 is as good.

**A wrong version:** `internet_checksum(payload)`. ICMP's checksum covers its own header too. The test does what the receiver does. It adds up the whole message and expects 0:

```text
  FAIL  TODO 7: build_icmp_echo
        test_packet.cpp:174: internet_checksum(ping) was 58820, expected 0
```

## TODO 8: one line per frame

```cpp
  const auto ip = Ipv4Header::parse(frame);
  const std::string src = ip.src.to_string(), dst = ip.dst.to_string();
  // Only a complete packet is sure to have a whole TCP/UDP/ICMP message behind the IP header.
  if (ip.is_fragment())
    return "IPv4 " + src + " > " + dst + " fragment at byte " + std::to_string(ip.fragment_offset);

  // Use the IP length, not the frame length: Ethernet pads short frames to 60 bytes, and that
  // padding is not part of the packet.
  ByteReader payload(frame.bytes(ip.payload_length()));
  auto with_ports = [&](std::uint16_t from, std::uint16_t to) {
    return src + ":" + std::to_string(from) + " > " + dst + ":" + std::to_string(to);
  };
  switch (ip.protocol) {
    case Ipv4Header::kTcp: {
      const auto tcp = TcpHeader::parse(payload);
      return "TCP " + with_ports(tcp.src_port, tcp.dst_port) + " [" +
             detail::describe_tcp_flags(tcp.flags) + "] " + std::to_string(payload.remaining()) + " bytes";
    }
    case Ipv4Header::kUdp: {
      const auto udp = UdpHeader::parse(payload);
      return "UDP " + with_ports(udp.src_port, udp.dst_port) + " " +
             std::to_string(udp.length - 8) + " bytes";
    }
    case Ipv4Header::kIcmp:
      return "ICMP " + src + " > " + dst + " " + detail::describe_icmp(IcmpHeader::parse(payload));
    default:
      return "IPv4 " + src + " > " + dst + " protocol " + std::to_string(ip.protocol);
  }
}
```

Three decisions are worth a second look.

**Fragments first.** A later piece has no TCP or UDP header. If you ask only for `more_fragments`, you miss the last piece, whose flag is 0 while its offset is not. Then data bytes are read as port numbers:

```text
  describe_frame(later) was UDP 192.168.1.50:52694 >
      192.168.1.23:9001 3 bytes, expected IPv4 192.168.1.50 >
      192.168.1.23 fragment at byte 1480
```

**A second reader for the payload.** `frame.bytes(ip.payload_length())` cuts the packet out of the frame, and everything after that works with this piece. If you go on with `frame`, the padding becomes data, and an empty acknowledgement seems to carry 6 bytes. There is a second advantage: an inner header cannot read beyond the end of its packet, whatever it claims.

**No `catch`.** The function describes or throws. Only the caller knows whether a damaged frame should be counted, printed or ignored. `sniff.cpp` prints it, `echo_light` counted it.

## TODO 9: the tap

```cpp
inline UniqueFd packet_socket(const std::string& interface) {
  const unsigned index = ::if_nametoindex(interface.c_str());
  if (index == 0) throw_errno("no such network interface: '" + interface + "'");

  // Protocol 0 means "deliver nothing yet". Asking for ETH_P_ALL right here would start queueing
  // frames from ALL interfaces before bind() below narrows it down to one.
  UniqueFd fd(::socket(AF_PACKET, SOCK_RAW | SOCK_CLOEXEC, 0));
  if (!fd) throw_errno("packet socket (needs root or CAP_NET_RAW)");

  sockaddr_ll address{};
  address.sll_family = AF_PACKET;
  address.sll_protocol = htons(ETH_P_ALL);
  address.sll_ifindex = static_cast<int>(index);
  if (::bind(fd.get(), reinterpret_cast<const sockaddr*>(&address), sizeof address) < 0)
    throw_errno("bind packet socket to " + interface);
  return fd;
}
```

This is `open_tap` from lesson 1. `if_nametoindex` sets `errno` to `ENODEV` if the interface does not exist, and `throw_errno` passes it on. If you see 768 in the test, `htons` is missing. The compiler cannot help you there, because both values are 16-bit numbers.

## The two programs

`pi_ping.cpp` was given. One function in it is worth reading, because it joins lesson 5 and your parser:

```cpp
bool is_our_reply(nk::ByteView message, bool raw, std::uint16_t id, std::uint16_t seq) {
  try {
    nk::ByteReader in(message);
    if (raw) nk::Ipv4Header::parse(in);
    const nk::ByteView icmp_bytes = message.subspan(in.position());
    const auto icmp = nk::IcmpHeader::parse(in);
    if (icmp.type != nk::IcmpHeader::kEchoReply || icmp.seq != seq) return false;
    if (raw && icmp.id != id) return false;   // without raw, the kernel chose the id and checks it
    return nk::internet_checksum(icmp_bytes) == 0;
  } catch (const nk::ParseError&) {
    return false;
  }
}
```

With a raw socket it takes the IPv4 header off first. `in.position()` then tells where the ICMP message begins. A damaged message is "not our reply", so here the `catch` returns `false` and the program goes on waiting.

And this is your sniffer in the practice network, while the Pi pinged the laptop once, sent a reading, and received a datagram for a port where nobody listens:

```text
ARP dc:a6:32:4b:07:1e > ff:ff:ff:ff:ff:ff
ARP a4:c3:f0:5d:88:21 > dc:a6:32:4b:07:1e
ICMP 192.168.1.50 > 192.168.1.23 echo request id=62374 seq=1
ICMP 192.168.1.23 > 192.168.1.50 echo reply id=62374 seq=1
TCP 192.168.1.50:56598 > 192.168.1.23:9000 [SYN] 0 bytes
TCP 192.168.1.23:9000 > 192.168.1.50:56598 [SYN ACK] 0 bytes
TCP 192.168.1.50:56598 > 192.168.1.23:9000 [ACK] 0 bytes
TCP 192.168.1.50:56598 > 192.168.1.23:9000 [PSH ACK] 11 bytes
TCP 192.168.1.23:9000 > 192.168.1.50:56598 [ACK] 0 bytes
TCP 192.168.1.50:56598 > 192.168.1.23:9000 [FIN ACK] 0 bytes
TCP 192.168.1.23:9000 > 192.168.1.50:56598 [FIN ACK] 0 bytes
TCP 192.168.1.50:56598 > 192.168.1.23:9000 [ACK] 0 bytes
UDP 192.168.1.23:55770 > 192.168.1.50:9999 2 bytes
ICMP 192.168.1.50 > 192.168.1.23 type 3 code 3
```

All of module 06 is in these fourteen lines: the question to everybody, the handshake, the 11 bytes of the reading, the goodbye. This time you wrote the program that reads them.

> **Pi 4B limit:** The sniffer copies, parses and prints in one thread. When a large download runs, the Pi cannot keep up. The socket's buffer fills, and the kernel drops copies. So "I did not see it" is no proof that it was not there. A filter in the kernel, as in the tutorial, helps more than a faster parser.

## Where this goes next

- **Module 19** turns the Pi from a listener into a network device. There you hold a packet and pass it on. `Ipv4Header` says where it wants to go, `MacAddr` is the key in a switch's table, and the checksum arithmetic from this lab lets a router correct the header after it changes the ttl.
- **Module 20** meets a stronger checksum, CRC32. It protects readings on the microSD card, and it also notices swapped bytes.
- **Module 21** returns to "one permission instead of root", for the whole device.
- `nk/packet.hpp` and `nk/raw_socket.hpp` are finished. Later modules use them without changes.
