// RoutingTable and decrement_ttl.
#include "expect.hpp"
#include "nk/router.hpp"

using namespace nk;

namespace {
void route_is(const RoutingTable& table, std::string_view address, std::optional<int> expected,
              const std::string& hint) {
  const auto got = table.lookup(ip(address));
  expect(got == expected, "lookup(" + std::string(address) + ") gave " + show(got) + ", expected " +
                              show(expected) + ". " + hint);
}
}  // namespace

TEST_CASE("lookup: one route, and an address that no route covers") {
  RoutingTable t;
  route_is(t, "10.1.0.2", std::nullopt, "The table is empty.");
  t.add(net("10.1.0.0/24"), 7);
  route_is(t, "10.1.0.2", 7, "It is inside 10.1.0.0/24.");
  route_is(t, "10.1.1.2", std::nullopt, "It is outside 10.1.0.0/24.");
}

TEST_CASE("lookup: the longest prefix wins, in whatever order the routes were added") {
  RoutingTable general_first, special_first;
  general_first.add(net("0.0.0.0/0"), 0);
  general_first.add(net("10.0.0.0/8"), 1);
  general_first.add(net("10.1.0.0/16"), 2);
  general_first.add(net("10.1.2.3/32"), 3);
  special_first.add(net("10.1.2.3/32"), 3);
  special_first.add(net("10.1.0.0/16"), 2);
  special_first.add(net("10.0.0.0/8"), 1);
  special_first.add(net("0.0.0.0/0"), 0);
  for (const RoutingTable* t : {&general_first, &special_first}) {
    const std::string hint = std::string("The routes were added with the ") +
                             (t == &general_first ? "shortest" : "longest") + " prefix first.";
    route_is(*t, "10.1.2.3", 3, hint);
    route_is(*t, "10.1.2.4", 2, hint);
    route_is(*t, "10.2.0.1", 1, hint);
    route_is(*t, "192.0.2.1", 0, hint + " Only the default route fits.");
  }
}

TEST_CASE("decrement_ttl: one less, and the checksum still fits") {
  std::uint32_t from = 12345;
  for (int ttl = 2; ttl < 256; ++ttl) {
    for (int protocol = 0; protocol < 256; protocol += 5) {
      from = from * 1664525 + 1013904223;   // other addresses, other checksums, other carries
      const std::size_t options = static_cast<std::size_t>(protocol % 3) * 4;
      Bytes p = ipv4_packet(static_cast<std::uint8_t>(ttl), "10.2.0.2", static_cast<std::uint8_t>(protocol), from, options);
      const Bytes want = ipv4_packet(static_cast<std::uint8_t>(ttl - 1), "10.2.0.2", static_cast<std::uint8_t>(protocol), from, options);
      const std::string which = "TTL " + std::to_string(ttl) + ", protocol " + std::to_string(protocol);
      expect(decrement_ttl(p), which + ": returned false, but there is time to live left");
      expect(p[8] == ttl - 1, which + ": the TTL byte is now " + std::to_string(p[8]));
      expect(internet_checksum(ByteView(p).first(20 + options)) == 0,
             which + ": the header checksum does not fit any more. Header:\n" + hexdump(ByteView(p).first(20 + options)));
      expect(p == want, which + ": other bytes than the TTL and the checksum changed");
    }
  }
}

TEST_CASE("decrement_ttl: with TTL 1 or 0 it returns false and changes nothing") {
  for (const int ttl : {1, 0}) {
    Bytes p = ipv4_packet(static_cast<std::uint8_t>(ttl), "10.2.0.2");
    const Bytes before = p;
    expect(!decrement_ttl(p), "TTL " + std::to_string(ttl) + ": returned true. This packet may not travel on.");
    expect(p == before, "TTL " + std::to_string(ttl) + ": returned false, but it changed the packet");
  }
}

TEST_CASE("decrement_ttl: does not hide damage behind a new checksum") {
  Bytes p = ipv4_packet(64, "10.2.0.2");
  p[13] ^= 1;   // one bit of the sender's address fell over on the way
  expect(decrement_ttl(p), "returned false for TTL 64");
  expect(internet_checksum(ByteView(p).first(20)) != 0,
         "the header arrived damaged and left with a fitting checksum. Adjust the old checksum "
         "by the difference; do not compute a new one.");
}

TEST_CASE("decrement_ttl: throws ParseError if it is not an IPv4 packet") {
  Bytes p = ipv4_packet(64, "10.2.0.2");
  CHECK_THROWS(decrement_ttl(std::span(p).first(19)), ParseError);
  p[0] = 0x60;
  CHECK_THROWS(decrement_ttl(p), ParseError);
}

TEST_MAIN()
