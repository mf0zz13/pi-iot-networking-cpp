// decide(): the whole router for one packet.
#include "expect.hpp"
#include "forward.hpp"

using namespace nk;

namespace {
RoutingTable two_networks() {
  RoutingTable t;
  t.add(net("10.1.0.0/24"), 0);
  t.add(net("10.2.0.0/24"), 1);
  return t;
}

const char* name(Verdict v) {
  switch (v) {
    case Verdict::Forward: return "Forward";
    case Verdict::Damaged: return "Damaged";
    case Verdict::NoRoute: return "NoRoute";
    case Verdict::Expired: return "Expired";
  }
  return "?";
}

void refused(Bytes packet, Verdict expected, const std::string& what) {
  const Bytes before = packet;
  const Decision d = decide(two_networks(), packet);
  expect(d.verdict == expected, what + ": the verdict was " + name(d.verdict) + ", expected " + name(expected));
  expect(packet == before, what + ": the verdict is right, but the packet was changed");
}
}  // namespace

TEST_CASE("decide: forwards with one TTL less and a checksum that fits") {
  for (const std::size_t options : {std::size_t{0}, std::size_t{8}}) {
    Bytes p = ipv4_packet(64, "10.2.0.2", 17, 0x0A010002, options);
    const Decision d = decide(two_networks(), p);
    expect(d.verdict == Verdict::Forward, std::string("a healthy packet with a route got the verdict ") + name(d.verdict));
    CHECK_EQ(d.port, 1);
    expect(p[8] == 63, "the TTL was 64 and is now " + std::to_string(p[8]) + ", expected 63");
    expect(internet_checksum(ByteView(p).first(20 + options)) == 0, "the header checksum does not fit any more");
  }
}

TEST_CASE("decide: no route") { refused(ipv4_packet(64, "192.0.2.1"), Verdict::NoRoute, "a packet for 192.0.2.1"); }

TEST_CASE("decide: time to live used up") { refused(ipv4_packet(1, "10.2.0.2"), Verdict::Expired, "a packet with TTL 1"); }

TEST_CASE("decide: with TTL 1 and no route, the missing route counts") {
  refused(ipv4_packet(1, "192.0.2.1"), Verdict::NoRoute, "a packet with TTL 1 for 192.0.2.1");
}

TEST_CASE("decide: damaged packets, and things that are no IPv4 packets") {
  Bytes flipped = ipv4_packet(64, "10.2.0.2");
  flipped[19] ^= 1;
  refused(flipped, Verdict::Damaged, "a header whose checksum does not fit");
  Bytes bad_option = ipv4_packet(64, "10.2.0.2", 17, 0x0A010002, 8);
  bad_option[21] ^= 1;
  refused(bad_option, Verdict::Damaged, "a header with a damaged option (the checksum covers options too)");
  Bytes six = ipv4_packet(64, "10.2.0.2");
  six[0] = 0x65;
  refused(six, Verdict::Damaged, "a packet of IP version 6");
  refused(Bytes{0x45, 0x00}, Verdict::Damaged, "two bytes");
  refused(Bytes{}, Verdict::Damaged, "an empty packet");
}

TEST_MAIN()
