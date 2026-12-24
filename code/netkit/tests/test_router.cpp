#include <nktest.hpp>

#include "nk/router.hpp"

using namespace nk;
using namespace std::chrono_literals;

namespace {
// Unwraps a result that must be there. Returns a copy, because CHECK_EQ keeps only a reference and
// *f() would refer into an optional that is already gone.
template <class T> T got(const std::optional<T>& result) { return result.value(); }

Ipv4Addr ip(std::string_view text) { return Ipv4Addr::parse(text).value(); }
Cidr net(std::string_view text) { return Cidr::parse(text).value(); }
MacAddr mac(std::string_view text) { return MacAddr::parse(text).value(); }

Bytes packet(std::uint8_t ttl, std::uint8_t protocol, std::uint32_t src, std::size_t options = 0) {
  const std::size_t header = 20 + options;
  Bytes p = ByteWriter().u8(static_cast<std::uint8_t>(0x40 | header / 4)).u8(0)
                .u16(static_cast<std::uint16_t>(header + 3)).u32(0).u8(ttl).u8(protocol).u16(0)
                .u32(src).u32(0x08080808).bytes(Bytes(options, 1)).text("abc").take();
  const auto sum = internet_checksum(ByteView(p).first(header));
  p[10] = static_cast<std::uint8_t>(sum >> 8);
  p[11] = static_cast<std::uint8_t>(sum);
  return p;
}
}  // namespace

TEST_CASE("RoutingTable: longest prefix wins in any order of adding") {
  RoutingTable a, b;
  a.add(net("0.0.0.0/0"), 0); a.add(net("10.0.0.0/8"), 1); a.add(net("10.1.0.0/16"), 2); a.add(net("10.1.2.3/32"), 3);
  b.add(net("10.1.2.3/32"), 3); b.add(net("10.1.0.0/16"), 2); b.add(net("10.0.0.0/8"), 1); b.add(net("0.0.0.0/0"), 0);
  for (const auto* t : {&a, &b}) {
    CHECK_EQ(got(t->lookup(ip("10.1.2.3"))), 3);
    CHECK_EQ(got(t->lookup(ip("10.1.2.4"))), 2);
    CHECK_EQ(got(t->lookup(ip("10.2.0.0"))), 1);
    CHECK_EQ(got(t->lookup(ip("11.0.0.0"))), 0);
    CHECK_EQ(got(t->lookup(ip("255.255.255.255"))), 0);
    CHECK_EQ(got(t->lookup(ip("0.0.0.0"))), 0);
  }
}

TEST_CASE("RoutingTable: no route, and replacing one") {
  RoutingTable t;
  CHECK(!t.lookup(ip("1.2.3.4")));
  t.add(net("192.168.1.0/24"), 1);
  CHECK(!t.lookup(ip("192.168.2.1")));
  CHECK_EQ(got(t.lookup(ip("192.168.1.255"))), 1);
  t.add(net("192.168.1.77/24"), 5);  // the same network
  CHECK_EQ(got(t.lookup(ip("192.168.1.1"))), 5);
}

TEST_CASE("decrement_ttl keeps the checksum right for every TTL") {
  std::uint32_t src = 12345;
  for (int ttl = 2; ttl < 256; ++ttl) {
    for (int protocol = 0; protocol < 256; ++protocol) {
      src = src * 1664525 + 1013904223;
      const std::size_t options = protocol % 3 * 4;
      Bytes p = packet(static_cast<std::uint8_t>(ttl), static_cast<std::uint8_t>(protocol), src, options);
      const Bytes expected = packet(static_cast<std::uint8_t>(ttl - 1), static_cast<std::uint8_t>(protocol), src, options);
      CHECK(decrement_ttl(p));
      CHECK(p == expected);
    }
  }
}

TEST_CASE("decrement_ttl does not repair a damaged header") {
  Bytes p = packet(64, 6, 1);
  p[13] ^= 1;
  CHECK(decrement_ttl(p));
  CHECK(internet_checksum(ByteView(p).first(20)) != 0);
}

TEST_CASE("decrement_ttl: expired or malformed") {
  for (std::uint8_t ttl : {std::uint8_t{0}, std::uint8_t{1}}) {
    Bytes p = packet(ttl, 6, 1);
    const Bytes before = p;
    CHECK(!decrement_ttl(p));
    CHECK(p == before);
  }
  Bytes p = packet(64, 6, 1);
  CHECK_THROWS(decrement_ttl(std::span(p).first(19)), ParseError);
  p[0] = 0x60;
  CHECK_THROWS(decrement_ttl(p), ParseError);
}

TEST_CASE("MacTable learns, moves, ages") {
  MacTable t(300s);
  const TimePoint start{};
  const auto a = mac("b8:27:eb:00:00:01");
  CHECK(!t.lookup(a, start));
  t.learn(a, 1, start);
  CHECK_EQ(got(t.lookup(a, start + 300s)), 1);
  CHECK(!t.lookup(a, start + 301s));
  t.learn(a, 2, start + 10s);
  CHECK_EQ(got(t.lookup(a, start + 301s)), 2);
}

TEST_CASE("MacTable ignores group addresses as a source") {
  MacTable t;
  t.learn(mac("ff:ff:ff:ff:ff:ff"), 1, {});
  t.learn(mac("01:00:5e:00:00:fb"), 1, {});
  CHECK(!t.lookup(mac("ff:ff:ff:ff:ff:ff"), {}));
  CHECK(!t.lookup(mac("01:00:5e:00:00:fb"), {}));
}

TEST_CASE("MacTable survives a flood of invented addresses") {
  MacTable t(300s);
  const TimePoint start{};
  auto invented = [](std::uint32_t i) {
    MacAddr m;
    m.bytes = {2, 0, 0, static_cast<std::uint8_t>(i >> 16), static_cast<std::uint8_t>(i >> 8), static_cast<std::uint8_t>(i)};
    return m;
  };
  const auto real = mac("b8:27:eb:00:00:01");
  t.learn(real, 1, start);
  std::uint32_t known = 0;
  for (std::uint32_t i = 0; i < 10000; ++i) t.learn(invented(i), 9, start);
  for (std::uint32_t i = 0; i < 10000; ++i) known += t.lookup(invented(i), start).has_value();
  CHECK_EQ(known, 4095u);
  t.learn(real, 2, start);  // known devices can still move
  CHECK_EQ(got(t.lookup(real, start)), 2);
  t.learn(invented(20000), 3, start + 301s);  // the flood has expired
  CHECK_EQ(got(t.lookup(invented(20000), start + 301s)), 3);
}

TEST_CASE("NatTable maps out and back") {
  NatTable nat(ip("203.0.113.5"));
  const NatTable::Endpoint laptop{ip("192.168.1.20"), 50000}, phone{ip("192.168.1.21"), 50000};
  const auto a = nat.outbound(laptop), b = nat.outbound(phone);
  CHECK_EQ(a.ip.to_string(), "203.0.113.5");
  CHECK_EQ(a.port, 40000);
  CHECK_EQ(b.port, 40001);
  CHECK(nat.outbound(laptop) == a);
  CHECK(nat.inbound(a.port) == laptop);
  CHECK(nat.inbound(b.port) == phone);
  CHECK(!nat.inbound(40002));
  CHECK(!nat.inbound(0));
}

TEST_CASE("NatTable runs out of ports without breaking existing ones") {
  NatTable nat(ip("203.0.113.5"), 65534);
  const NatTable::Endpoint one{ip("10.0.0.1"), 1}, two{ip("10.0.0.1"), 2}, three{ip("10.0.0.1"), 3};
  CHECK_EQ(nat.outbound(one).port, 65534);
  CHECK_EQ(nat.outbound(two).port, 65535);
  CHECK_THROWS(nat.outbound(three), std::runtime_error);
  CHECK_THROWS(nat.outbound(three), std::runtime_error);
  CHECK_EQ(nat.outbound(one).port, 65534);
  CHECK(nat.inbound(65535) == two);
  CHECK(!nat.inbound(0));
  CHECK_THROWS(NatTable(ip("1.1.1.1"), 0), std::invalid_argument);
}

TEST_MAIN()
