// M18 — Reading and building raw packets: Ethernet, IPv4, TCP, UDP, ICMP.
//
// Every parse() takes a ByteReader, reads exactly one header (options included) and leaves the
// reader at the first byte of the payload. Packets come from strangers, so every length field is
// checked before it is used; a length that lies throws ParseError.
//
// YOUR LAB: eight TODOs in this file, the ninth in raw_socket.hpp. IcmpHeader::parse is done and
// shows the style. When you start on a TODO, delete its throw and its (void) line.
#pragma once
#include <array>
#include <charconv>
#include <compare>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <stdexcept>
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
    // TODO 1: exactly 17 characters: six times two hex digits, with ":" between them.
    // Anything else is nullopt. std::from_chars(first, last, value, 16) reads hex.
    (void)text;
    throw std::logic_error("TODO 1: MacAddr::parse");
  }

  auto operator<=>(const MacAddr&) const = default;
};

struct EthernetHeader {
  static constexpr std::uint16_t kIpv4 = 0x0800, kArp = 0x0806, kIpv6 = 0x86DD;

  MacAddr dst, src;  // destination first: a switch can decide before the rest has arrived
  std::uint16_t ether_type = 0;

  static EthernetHeader parse(ByteReader& in) {
    // TODO 2: two MAC addresses (destination first), then the type.
    (void)in;
    throw std::logic_error("TODO 2: EthernetHeader::parse");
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
    // TODO 3: read all fields in the order of the table in lesson 2, skip the options,
    // and refuse every length that lies. Requirement 3 lists the checks.
    (void)in;
    throw std::logic_error("TODO 3: Ipv4Header::parse");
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
    // TODO 4: the fields in order. The header length is in the HIGH four bits.
    // Skip the options, so that `in` ends at the first byte of data.
    (void)in;
    throw std::logic_error("TODO 4: TcpHeader::parse");
  }
};

struct UdpHeader {
  std::uint16_t src_port = 0, dst_port = 0;
  std::uint16_t length = 0;  // header + payload, so never below 8
  std::uint16_t checksum = 0;

  static UdpHeader parse(ByteReader& in) {
    // TODO 5: four numbers, and two checks on the length.
    (void)in;
    throw std::logic_error("TODO 5: UdpHeader::parse");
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
  // TODO 6: add up, fold the carries, flip. Think of an odd number of bytes.
  (void)data;
  throw std::logic_error("TODO 6: internet_checksum");
}

// A ping, ready for icmp_socket(). (No IP header: the kernel adds that.)
inline Bytes build_icmp_echo(std::uint16_t id, std::uint16_t seq, ByteView payload) {
  // TODO 7: type 8, code 0, checksum, id, seq, payload. The checksum covers the whole
  // message, with 0 in its own place.
  (void)id; (void)seq; (void)payload;
  throw std::logic_error("TODO 7: build_icmp_echo");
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

  // TODO 8: describe an IPv4 packet. Requirement 8 lists the texts. describe_tcp_flags() and
  // describe_icmp() above are ready to use. Think of fragments and of padding.
  throw std::logic_error("TODO 8: describe_frame, IPv4 part");
}

}  // namespace nk
