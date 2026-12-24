// M18 — Reading and building raw packets: Ethernet, IPv4, TCP, UDP, ICMP.
//
// Every parse() takes a ByteReader, reads exactly one header (options included) and leaves the
// reader at the first byte of the payload. Packets come from strangers, so every length field is
// checked before it is used; a length that lies throws ParseError.
#pragma once
#include <array>
#include <charconv>
#include <compare>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>

#include "nk/bytes.hpp"
#include "nk/ipv4.hpp"

namespace nk {

struct MacAddr {
  std::array<std::uint8_t, 6> bytes{};

  std::string to_string() const {
    char text[18];
    std::snprintf(text, sizeof text, "%02x:%02x:%02x:%02x:%02x:%02x", bytes[0], bytes[1], bytes[2],
                  bytes[3], bytes[4], bytes[5]);
    return text;
  }

  // Accepts exactly "b8:27:eb:01:02:03" (upper or lower case).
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

  auto operator<=>(const MacAddr&) const = default;
};

struct EthernetHeader {
  static constexpr std::uint16_t kIpv4 = 0x0800, kArp = 0x0806, kIpv6 = 0x86DD;

  MacAddr dst, src;  // destination first: a switch can decide before the rest has arrived
  std::uint16_t ether_type = 0;

  static EthernetHeader parse(ByteReader& in) {
    EthernetHeader h;
    for (auto& byte : h.dst.bytes) byte = in.u8();
    for (auto& byte : h.src.bytes) byte = in.u8();
    h.ether_type = in.u16();
    return h;
  }
};

struct Ipv4Header {
  static constexpr std::uint8_t kIcmp = 1, kTcp = 6, kUdp = 17;

  std::uint8_t ihl = 5;            // header length in 32-bit words, 5..15
  std::uint8_t tos = 0;            // priority bits
  std::uint16_t total_length = 0;  // header + payload, in bytes
  std::uint16_t id = 0;
  bool dont_fragment = false;
  bool more_fragments = false;
  std::uint16_t fragment_offset = 0;  // in bytes (the wire counts in units of 8)
  std::uint8_t ttl = 0;
  std::uint8_t protocol = 0;
  std::uint16_t checksum = 0;  // not verified here: internet_checksum(whole header) must be 0
  Ipv4Addr src{}, dst{};

  std::size_t header_length() const { return ihl * std::size_t{4}; }
  std::size_t payload_length() const { return total_length - header_length(); }
  bool is_fragment() const { return more_fragments || fragment_offset != 0; }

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
};

struct TcpHeader {
  static constexpr std::uint8_t kFin = 0x01, kSyn = 0x02, kRst = 0x04, kPsh = 0x08, kAck = 0x10;

  std::uint16_t src_port = 0, dst_port = 0;
  std::uint32_t seq = 0, ack = 0;
  std::uint8_t data_offset = 5;  // header length in 32-bit words, 5..15
  std::uint8_t flags = 0;
  std::uint16_t window = 0, checksum = 0, urgent = 0;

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
};

struct UdpHeader {
  std::uint16_t src_port = 0, dst_port = 0;
  std::uint16_t length = 0;  // header + payload, so never below 8
  std::uint16_t checksum = 0;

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
};

struct IcmpHeader {
  static constexpr std::uint8_t kEchoReply = 0, kEchoRequest = 8;

  std::uint8_t type = 0, code = 0;
  std::uint16_t checksum = 0;
  std::uint16_t id = 0, seq = 0;  // only meaningful for echo request and echo reply

  static IcmpHeader parse(ByteReader& in) {
    IcmpHeader h;
    h.type = in.u8();
    h.code = in.u8();
    h.checksum = in.u16();
    h.id = in.u16();
    h.seq = in.u16();
    return h;
  }
};

// The checksum of IPv4, ICMP, UDP and TCP: add the data up as 16-bit big-endian numbers, add the
// carries back in at the bottom, flip all bits.
// To create one: put 0 in the checksum field, compute, store the result.
// To verify one: compute over everything, checksum field included. Intact data gives 0.
inline std::uint16_t internet_checksum(ByteView data) {
  std::uint64_t sum = 0;  // wide enough that the carries of any buffer we can hold fit
  for (std::size_t i = 0; i + 1 < data.size(); i += 2) sum += (data[i] << 8) | data[i + 1];
  if (data.size() % 2 == 1) sum += data.back() << 8;  // odd length: pretend a 0 byte follows
  while (sum > 0xFFFF) sum = (sum & 0xFFFF) + (sum >> 16);
  return static_cast<std::uint16_t>(~sum);
}

// A ping, ready for icmp_socket(). (No IP header: the kernel adds that.)
inline Bytes build_icmp_echo(std::uint16_t id, std::uint16_t seq, ByteView payload) {
  auto build = [&](std::uint16_t checksum) {
    ByteWriter out;
    out.u8(IcmpHeader::kEchoRequest).u8(0).u16(checksum).u16(id).u16(seq).bytes(payload);
    return out.take();
  };
  return build(internet_checksum(build(0)));
}

namespace detail {
inline std::string describe_tcp_flags(std::uint8_t flags) {
  std::string text;
  auto add = [&](std::uint8_t bit, const char* name) {
    if (flags & bit) text += (text.empty() ? "" : " ") + std::string(name);
  };
  add(TcpHeader::kSyn, "SYN");
  add(TcpHeader::kFin, "FIN");
  add(TcpHeader::kRst, "RST");
  add(TcpHeader::kPsh, "PSH");
  add(TcpHeader::kAck, "ACK");
  return text;
}

inline std::string describe_icmp(const IcmpHeader& icmp) {
  const std::string numbers = " id=" + std::to_string(icmp.id) + " seq=" + std::to_string(icmp.seq);
  if (icmp.type == IcmpHeader::kEchoRequest) return "echo request" + numbers;
  if (icmp.type == IcmpHeader::kEchoReply) return "echo reply" + numbers;
  return "type " + std::to_string(icmp.type) + " code " + std::to_string(icmp.code);
}
}  // namespace detail

// One line for a sniffer, for example:
//   TCP 192.168.1.20:51000 > 192.168.1.10:22 [SYN] 0 bytes
//   ICMP 192.168.1.20 > 192.168.1.10 echo request id=7 seq=1
//   ARP b8:27:eb:01:02:03 > ff:ff:ff:ff:ff:ff
// Throws ParseError on a malformed frame, so a sniffer's loop must catch it and carry on.
inline std::string describe_frame(ByteView ethernet_frame) {
  ByteReader frame(ethernet_frame);
  const auto eth = EthernetHeader::parse(frame);
  const std::string macs = " " + eth.src.to_string() + " > " + eth.dst.to_string();
  if (eth.ether_type == EthernetHeader::kArp) return "ARP" + macs;
  if (eth.ether_type == EthernetHeader::kIpv6) return "IPv6" + macs;
  if (eth.ether_type != EthernetHeader::kIpv4) {
    char type[7];
    std::snprintf(type, sizeof type, "0x%04x", eth.ether_type);
    return "type " + std::string(type) + macs;
  }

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

}  // namespace nk
