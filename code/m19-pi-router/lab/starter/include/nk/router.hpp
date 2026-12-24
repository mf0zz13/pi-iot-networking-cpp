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
    // TODO 2: go through routes_ and remember the best one that contains the address. "Best" means
    //         the longest prefix, wherever it stands in the list. No route fits: nullopt.
    (void)address;   // delete this line
    throw std::logic_error("TODO 2: RoutingTable::lookup");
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
  // TODO 3: a) Read the header with Ipv4Header::parse. It throws ParseError for us.
  //         b) TTL 1 or 0: return false and change nothing.
  //         c) Lower the TTL (byte 8).
  //         d) Repair the checksum (bytes 10 and 11) by the difference. Do not compute a new one:
  //            that would hide damage. The 16-bit number that changes is TTL and protocol
  //            together; for `before` and `after` of that number the rule is, with every carry
  //            added back in at the bottom:   new = ~(~old + ~before + after)
  (void)ipv4_packet;   // delete this line
  throw std::logic_error("TODO 3: decrement_ttl");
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
    // TODO 4: a) A group address (lowest bit of the first byte is 1) is never a sender: ignore it.
    //         b) If the table already holds kMaxEntries and `mac` is not one of them, remove every
    //            entry older than max_age_ (std::erase_if). Still full: do not learn this one.
    //         c) Remember port and time. A known device may have moved: overwrite.
    (void)mac;    // delete these three lines
    (void)port;
    (void)now;
    throw std::logic_error("TODO 4: MacTable::learn");
  }

  // nullopt means "don't know": send the frame out of every port except the one it came from.
  std::optional<int> lookup(MacAddr mac, TimePoint now) const {
    // TODO 5: the port of this device. Unknown, or older than max_age_: nullopt.
    //         An entry that is exactly max_age_ old still counts.
    (void)mac;   // delete these two lines
    (void)now;
    throw std::logic_error("TODO 5: MacTable::lookup");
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
    // TODO 6: a) Known already? Return public_ip_ with the same port as before.
    //         b) next_port_ above 65535: throw std::runtime_error.
    //         c) Otherwise hand out next_port_, count it up, and remember the pair in BOTH maps.
    (void)inside;   // delete this line
    throw std::logic_error("TODO 6: NatTable::outbound");
  }

  // Who a packet arriving at this public port is for. nullopt: nobody inside asked for it, so
  // drop it. That is why NAT also blocks unexpected visitors.
  std::optional<Endpoint> inbound(std::uint16_t public_port) const {
    // TODO 7: who is behind this public port? Nobody: nullopt.
    (void)public_port;   // delete this line
    throw std::logic_error("TODO 7: NatTable::inbound");
  }

 private:
  Ipv4Addr public_ip_;
  std::uint32_t next_port_;  // wider than a port on purpose: 16 bits would wrap from 65535 to 0
  std::map<Endpoint, std::uint16_t> public_ports_;
  std::map<std::uint16_t, Endpoint> insides_;
};

}  // namespace nk
