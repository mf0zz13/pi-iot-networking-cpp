// The heart of the router: what happens to ONE packet. No descriptors in here, so the tests can
// try every case without root and without a network.
#pragma once
#include <algorithm>
#include <cstdint>
#include <span>

#include "nk/bytes.hpp"
#include "nk/ipv4.hpp"
#include "nk/packet.hpp"
#include "nk/router.hpp"

enum class Verdict {
  Forward,   // send it out through Decision::port
  Damaged,   // not a healthy IPv4 packet: drop it and say nothing
  NoRoute,   // drop it and tell the sender
  Expired,   // the TTL is used up: drop it and tell the sender
};

struct Decision {
  Verdict verdict;
  int port = -1;   // only meaningful for Forward
};

// Changes the packet only if the verdict is Forward: then the TTL is one lower and the checksum
// fits again.
inline Decision decide(const nk::RoutingTable& routes, std::span<std::uint8_t> packet) {
  try {
    nk::ByteReader in(packet);
    const auto ip = nk::Ipv4Header::parse(in);
    if (nk::internet_checksum(packet.first(ip.header_length())) != 0) return {Verdict::Damaged};
    const auto port = routes.lookup(ip.dst);
    if (!port) return {Verdict::NoRoute};
    if (!nk::decrement_ttl(packet)) return {Verdict::Expired};
    return {Verdict::Forward, *port};
  } catch (const nk::ParseError&) {
    return {Verdict::Damaged};   // a stranger's bad packet must not stop the router
  }
}

// GIVEN. The router's letter to the sender of a dropped packet, or an empty result if none may be
// sent. type 11 code 0: "time to live exceeded". type 3 code 0: "destination net unreachable".
// It carries the start of the dropped packet, so the sender can see which one it was.
inline nk::Bytes icmp_error(std::uint8_t type, nk::ByteView dropped, nk::Ipv4Addr own_address) {
  nk::ByteReader in(dropped);
  const auto ip = nk::Ipv4Header::parse(in);
  // Never answer an ICMP message other than a ping: two routers could send each other errors
  // about errors for ever. And only the first piece of a fragmented packet gets an answer.
  if (ip.fragment_offset != 0) return {};
  if (ip.protocol == nk::Ipv4Header::kIcmp &&
      (in.remaining() == 0 || dropped[in.position()] != nk::IcmpHeader::kEchoRequest)) return {};

  const std::size_t quoted = std::min(ip.header_length() + 8, dropped.size());
  auto icmp = [&](std::uint16_t checksum) {
    return nk::ByteWriter().u8(type).u8(0).u16(checksum).u32(0).bytes(dropped.first(quoted)).take();
  };
  const nk::Bytes message = icmp(nk::internet_checksum(icmp(0)));
  auto header = [&](std::uint16_t checksum) {
    return nk::ByteWriter().u8(0x45).u8(0).u16(static_cast<std::uint16_t>(20 + message.size()))
        .u32(0).u8(64).u8(nk::Ipv4Header::kIcmp).u16(checksum).u32(own_address.value).u32(ip.src.value).take();
  };
  return nk::ByteWriter().bytes(header(nk::internet_checksum(header(0)))).bytes(message).take();
}
