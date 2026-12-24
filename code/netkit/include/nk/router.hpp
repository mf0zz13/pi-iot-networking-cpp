// M19 — The decisions inside a router (RoutingTable, decrement_ttl), a switch (MacTable) and a home
// gateway (NatTable). No sockets in here: plain data in, decision out, so all of it can be tested
// without a network. A "port" in RoutingTable and MacTable is one of your own interfaces, numbered
// however you like; in NatTable it is a TCP or UDP port.
#pragma once
#include <chrono>
#include <compare>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <vector>

#include "nk/bytes.hpp"
#include "nk/ipv4.hpp"
#include "nk/packet.hpp"

namespace nk {

class RoutingTable {
 public:
  // Adding the same network again replaces the old route.
  void add(Cidr network, int port) {
    for (auto& route : routes_) {
      if (route.network.network == network.network && route.network.prefix == network.prefix) {
        route.port = port;
        return;
      }
    }
    routes_.push_back({network, port});
  }

  // Longest prefix wins: the most specific network that contains the address. The default route
  // 0.0.0.0/0 contains everything but has the shortest prefix, so it only wins when nothing else
  // matches. A linear search is plenty for the handful of routes on a Pi; big routers use a tree.
  std::optional<int> lookup(Ipv4Addr address) const {
    const Route* best = nullptr;
    for (const auto& route : routes_) {
      if (!route.network.contains(address)) continue;
      if (best == nullptr || route.network.prefix > best->network.prefix) best = &route;
    }
    if (best == nullptr) return std::nullopt;
    return best->port;
  }

 private:
  struct Route {
    Cidr network;
    int port;
  };
  std::vector<Route> routes_;
};

// Call this on every packet you forward. Returns false, leaving the packet untouched, when its
// time to live is used up: drop it then, or two routers pointing at each other would pass it back
// and forth for ever. Throws ParseError if this is not an IPv4 packet.
inline bool decrement_ttl(std::span<std::uint8_t> ipv4_packet) {
  ByteReader reader(ipv4_packet);
  const auto header = Ipv4Header::parse(reader);
  if (header.ttl <= 1) return false;

  // The header changed, so its checksum must change too. We adjust the old checksum by the
  // difference instead of computing a new one. That is less work, and it is safer: if the header
  // was damaged on the way, a brand new checksum would hide the damage from the receiver.
  // The rule (RFC 1624) for a 16-bit word going from `before` to `after`, in one's complement:
  //   new = ~(~old + ~before + after)
  constexpr std::size_t kTtl = 8, kChecksum = 10;  // byte offsets in the IPv4 header
  const std::uint32_t before = (header.ttl << 8) | header.protocol;  // TTL shares its word
  const std::uint32_t after = before - 0x0100;
  std::uint32_t sum = (~header.checksum & 0xFFFF) + (~before & 0xFFFF) + after;
  while (sum > 0xFFFF) sum = (sum & 0xFFFF) + (sum >> 16);
  const std::uint32_t checksum = ~sum & 0xFFFF;

  ipv4_packet[kTtl] = static_cast<std::uint8_t>(header.ttl - 1);
  ipv4_packet[kChecksum] = static_cast<std::uint8_t>(checksum >> 8);
  ipv4_packet[kChecksum + 1] = static_cast<std::uint8_t>(checksum & 0xFF);
  return true;
}

// The caller passes the time in, so a test can move the clock instead of waiting five minutes.
using TimePoint = std::chrono::steady_clock::time_point;

// What a switch remembers: which port each device was last heard on.
class MacTable {
 public:
  explicit MacTable(std::chrono::seconds max_age = std::chrono::seconds(300)) : max_age_(max_age) {}

  // Call with the SOURCE address of every frame. A device that moved to another port is
  // corrected by the first frame it sends from there.
  void learn(MacAddr mac, int port, TimePoint now) {
    // The lowest bit of the first byte marks group addresses (broadcast, multicast). Nobody can
    // send from one; learning it would aim all broadcasts at a single port.
    if (mac.bytes[0] & 0x01) return;
    // Anyone can invent source addresses, so the table needs a limit. When it is full we forget
    // stale entries; if there are none, we don't learn. Unknown addresses are flooded: slow, safe.
    if (entries_.size() >= kMaxEntries && !entries_.contains(mac)) {
      std::erase_if(entries_, [&](const auto& item) { return now - item.second.seen > max_age_; });
      if (entries_.size() >= kMaxEntries) return;
    }
    entries_[mac] = {port, now};
  }

  // nullopt means "don't know": send the frame out of every port except the one it came from.
  std::optional<int> lookup(MacAddr mac, TimePoint now) const {
    const auto found = entries_.find(mac);
    if (found == entries_.end() || now - found->second.seen > max_age_) return std::nullopt;
    return found->second.port;
  }

 private:
  static constexpr std::size_t kMaxEntries = 4096;
  struct Entry {
    int port;
    TimePoint seen;
  };
  std::chrono::seconds max_age_;
  std::map<MacAddr, Entry> entries_;
};

// Lets many inside devices share one public address, by giving each inside endpoint a public port
// of its own. TCP and UDP ports are separate number spaces: use one table for each.
class NatTable {
 public:
  explicit NatTable(Ipv4Addr public_ip, std::uint16_t first_port = 40000)
      : public_ip_(public_ip), next_port_(first_port) {
    if (first_port == 0) throw std::invalid_argument("NatTable: port 0 is not a real port");
  }

  struct Endpoint {
    Ipv4Addr ip{};
    std::uint16_t port = 0;
    auto operator<=>(const Endpoint&) const = default;
  };

  // The public endpoint to write into an outgoing packet as its source. The same inside endpoint
  // always gets the same answer, otherwise a connection would change port halfway through.
  // Ports are handed out from first_port up to 65535 and never reused. When they run out this
  // throws std::runtime_error for NEW endpoints: drop that packet; existing ones keep working.
  // (A real gateway also forgets idle mappings, which is why home routers rarely run out.)
  Endpoint outbound(Endpoint inside) {
    const auto found = public_ports_.find(inside);
    if (found != public_ports_.end()) return {public_ip_, found->second};
    if (next_port_ > 65535) throw std::runtime_error("NatTable: no public ports left");
    const auto port = static_cast<std::uint16_t>(next_port_++);
    public_ports_[inside] = port;
    insides_[port] = inside;
    return {public_ip_, port};
  }

  // Who a packet arriving at this public port is for. nullopt: nobody inside asked for it, so
  // drop it. That is why NAT also blocks unexpected visitors.
  std::optional<Endpoint> inbound(std::uint16_t public_port) const {
    const auto found = insides_.find(public_port);
    if (found == insides_.end()) return std::nullopt;
    return found->second;
  }

 private:
  Ipv4Addr public_ip_;
  std::uint32_t next_port_;  // wider than a port on purpose: 16 bits would wrap from 65535 to 0
  std::map<Endpoint, std::uint16_t> public_ports_;
  std::map<std::uint16_t, Endpoint> insides_;
};

}  // namespace nk
