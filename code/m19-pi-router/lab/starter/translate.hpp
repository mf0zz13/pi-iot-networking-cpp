// GIVEN. NAT for whole packets: uses your NatTable and rewrites addresses, ports and checksums.
// The method is that of the demo nat_by_hand.cpp, extended to TCP and ping. A ping has no port;
// its id number does the same job.
#pragma once
#include <cstdint>
#include <optional>

#include "nk/bytes.hpp"
#include "nk/ipv4.hpp"
#include "nk/packet.hpp"
#include "nk/router.hpp"

class Translator {
 public:
  explicit Translator(nk::Ipv4Addr public_ip) : tcp_(public_ip), udp_(public_ip), icmp_(public_ip) {}

  // For a packet that leaves: the sender becomes the public address. False: drop it.
  bool outbound(nk::Bytes& packet) {
    const auto where = find(packet, true);
    if (!where) return false;
    const nk::NatTable::Endpoint inside{nk::Ipv4Addr{get32(packet, kSender)}, get16(packet, where->id_at)};
    rewrite(packet, *where, kSender, where->table->outbound(inside));
    return true;
  }

  // For a packet that arrives: the receiver becomes the inside address. False: nobody asked for it.
  bool inbound(nk::Bytes& packet) {
    const auto where = find(packet, false);
    if (!where) return false;
    const auto inside = where->table->inbound(get16(packet, where->id_at));
    if (!inside) return false;
    rewrite(packet, *where, kReceiver, *inside);
    return true;
  }

 private:
  static constexpr std::size_t kIpSum = 10, kSender = 12, kReceiver = 16;   // in the IP header

  struct Place {
    nk::NatTable* table;
    std::size_t id_at;         // the port, or the id of a ping
    std::size_t checksum_at;
    bool covers_addresses;     // TCP and UDP add the addresses to their checksum, ICMP does not
    bool is_udp;
  };

  // Limits of this small translator: no fragments (only the first one has ports), and no ICMP
  // errors, which carry a whole translated header inside.
  std::optional<Place> find(nk::ByteView packet, bool leaving) {
    nk::ByteReader in(packet);
    const auto ip = nk::Ipv4Header::parse(in);
    const std::size_t start = in.position();
    if (ip.is_fragment()) return std::nullopt;
    switch (ip.protocol) {
      case nk::Ipv4Header::kTcp:
        nk::TcpHeader::parse(in);
        return Place{&tcp_, start + (leaving ? 0 : 2), start + 16, true, false};
      case nk::Ipv4Header::kUdp:
        nk::UdpHeader::parse(in);
        return Place{&udp_, start + (leaving ? 0 : 2), start + 6, true, true};
      case nk::Ipv4Header::kIcmp: {
        const auto type = nk::IcmpHeader::parse(in).type;
        if (type != (leaving ? nk::IcmpHeader::kEchoRequest : nk::IcmpHeader::kEchoReply)) return std::nullopt;
        return Place{&icmp_, start + 4, start + 2, false, false};
      }
      default: return std::nullopt;
    }
  }

  static void rewrite(nk::Bytes& p, const Place& where, std::size_t ip_at, nk::NatTable::Endpoint to) {
    const bool repair_inner = !(where.is_udp && get16(p, where.checksum_at) == 0);   // 0: not used
    for (const std::size_t half : {std::size_t{0}, std::size_t{2}}) {
      const std::uint16_t before = get16(p, ip_at + half);
      const auto after = static_cast<std::uint16_t>(to.ip.value >> (half == 0 ? 16 : 0));
      repair(p, kIpSum, before, after);
      if (where.covers_addresses && repair_inner) repair(p, where.checksum_at, before, after);
      put16(p, ip_at + half, after);
    }
    if (repair_inner) repair(p, where.checksum_at, get16(p, where.id_at), to.port);
    put16(p, where.id_at, to.port);
    // In UDP a checksum of 0 means "none". 0xFFFF counts the same in this arithmetic.
    if (where.is_udp && repair_inner && get16(p, where.checksum_at) == 0) put16(p, where.checksum_at, 0xFFFF);
  }

  static void repair(nk::Bytes& p, std::size_t at, std::uint16_t before, std::uint16_t after) {
    std::uint32_t sum = (~get16(p, at) & 0xFFFF) + (~before & 0xFFFF) + after;
    while (sum > 0xFFFF) sum = (sum & 0xFFFF) + (sum >> 16);
    put16(p, at, static_cast<std::uint16_t>(~sum));
  }

  static std::uint16_t get16(nk::ByteView p, std::size_t at) {
    return static_cast<std::uint16_t>(p[at] << 8 | p[at + 1]);
  }
  static std::uint32_t get32(nk::ByteView p, std::size_t at) {
    return static_cast<std::uint32_t>(get16(p, at)) << 16 | get16(p, at + 2);
  }
  static void put16(nk::Bytes& p, std::size_t at, std::uint16_t v) {
    p[at] = static_cast<std::uint8_t>(v >> 8);
    p[at + 1] = static_cast<std::uint8_t>(v & 0xFF);
  }

  nk::NatTable tcp_, udp_, icmp_;   // separate number spaces, so separate tables
};
