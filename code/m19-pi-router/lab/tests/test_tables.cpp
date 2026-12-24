// MacTable and NatTable. The tests bring their own clock, so nobody waits five minutes.
#include "expect.hpp"
#include "nk/router.hpp"

using namespace nk;
using namespace std::chrono_literals;

namespace {
const TimePoint start{};

void heard_on(const MacTable& table, const MacAddr& who, TimePoint now, std::optional<int> expected,
              const std::string& hint) {
  const auto got = table.lookup(who, now);
  expect(got == expected, "lookup(" + who.to_string() + ") gave " + show(got) + ", expected " +
                              show(expected) + ". " + hint);
}

MacAddr invented(std::uint32_t i) {
  MacAddr m;
  m.bytes = {2, 0, 0, static_cast<std::uint8_t>(i >> 16), static_cast<std::uint8_t>(i >> 8), static_cast<std::uint8_t>(i)};
  return m;
}
}  // namespace

TEST_CASE("MacTable: learns a device, and notices when it moves") {
  MacTable t;
  const MacAddr pi = mac("dc:a6:32:4b:07:1e"), laptop = mac("a4:c3:f0:5d:88:21");
  heard_on(t, pi, start, std::nullopt, "Nothing was learned yet.");
  t.learn(pi, 1, start);
  t.learn(laptop, 2, start);
  heard_on(t, pi, start, 1, "It was heard on port 1.");
  heard_on(t, laptop, start, 2, "It was heard on port 2.");
  t.learn(pi, 4, start + 1s);
  heard_on(t, pi, start + 1s, 4, "Its last frame came from port 4: the cable was moved.");
}

TEST_CASE("MacTable: forgets a device that was silent for longer than max_age") {
  MacTable t(300s);
  const MacAddr pi = mac("dc:a6:32:4b:07:1e");
  t.learn(pi, 1, start);
  heard_on(t, pi, start + 300s, 1, "Exactly max_age is not too old.");
  heard_on(t, pi, start + 301s, std::nullopt, "That is older than max_age.");
  t.learn(pi, 1, start + 200s);
  heard_on(t, pi, start + 450s, 1, "Its last frame was 250 seconds ago. Every frame counts as a new sign of life.");
}

TEST_CASE("MacTable: a group address is never learned") {
  MacTable t;
  for (const char* group : {"ff:ff:ff:ff:ff:ff", "01:00:5e:00:00:fb"}) {
    t.learn(mac(group), 1, start);
    heard_on(t, mac(group), start, std::nullopt, "This is a group, not one device: its frames must go to every port.");
  }
}

TEST_CASE("MacTable: 10000 invented senders do not fill the memory") {
  MacTable t(300s);
  const MacAddr pi = mac("dc:a6:32:4b:07:1e");
  t.learn(pi, 1, start);
  for (std::uint32_t i = 0; i < 10000; ++i) t.learn(invented(i), 9, start);
  std::uint32_t known = 0;
  for (std::uint32_t i = 0; i < 10000; ++i) known += t.lookup(invented(i), start).has_value();
  CHECK_EQ(known, 4095u);   // 4096 entries, and one of them is the Pi
  heard_on(t, pi, start, 1, "It was there before the flood. A full table must not throw out fresh entries.");
  t.learn(pi, 2, start + 1s);
  heard_on(t, pi, start + 1s, 2, "The table is full, but a device that is in it can still move.");
  t.learn(invented(20000), 3, start + 302s);
  heard_on(t, invented(20000), start + 302s, 3, "By now the invented ones are too old. A full table throws those out.");
}

TEST_CASE("NatTable: every inside endpoint gets a public port of its own, and keeps it") {
  NatTable nat(ip("198.51.100.7"));
  const NatTable::Endpoint pi{ip("192.168.1.50"), 50000}, laptop{ip("192.168.1.23"), 50000};
  const NatTable::Endpoint a = nat.outbound(pi), b = nat.outbound(laptop);
  CHECK_EQ(a.ip.to_string(), "198.51.100.7");
  CHECK_EQ(a.port, 40000);
  CHECK_EQ(b.ip.to_string(), "198.51.100.7");
  CHECK_EQ(b.port, 40001);
  expect(nat.outbound(pi) == a, "the second packet of the same inside endpoint got port " +
                                    std::to_string(nat.outbound(pi).port) + ", the first one had 40000");
}

TEST_CASE("NatTable: the way back in") {
  NatTable nat(ip("198.51.100.7"), 61000);
  const NatTable::Endpoint pi{ip("192.168.1.50"), 50000}, laptop{ip("192.168.1.23"), 50000};
  nat.outbound(pi);
  nat.outbound(laptop);
  expect(nat.inbound(61000) == pi, "public port 61000 belongs to 192.168.1.50:50000");
  expect(nat.inbound(61001) == laptop, "public port 61001 belongs to 192.168.1.23:50000");
  expect(!nat.inbound(61002), "nobody was given port 61002, so the answer is nullopt");
  expect(!nat.inbound(50000), "50000 is an inside port. inbound() asks for a public one.");
}

TEST_CASE("NatTable: when the ports run out, new endpoints fail and old ones keep working") {
  NatTable nat(ip("198.51.100.7"), 65534);
  const NatTable::Endpoint one{ip("10.0.0.1"), 1}, two{ip("10.0.0.1"), 2}, three{ip("10.0.0.1"), 3};
  CHECK_EQ(nat.outbound(one).port, 65534);
  CHECK_EQ(nat.outbound(two).port, 65535);
  CHECK_THROWS(nat.outbound(three), std::runtime_error);
  CHECK_THROWS(nat.outbound(three), std::runtime_error);
  CHECK_EQ(nat.outbound(one).port, 65534);
  expect(nat.inbound(65535) == two, "public port 65535 belongs to the second endpoint");
  expect(!nat.inbound(0), "port 0 was never handed out");
}

TEST_MAIN()
