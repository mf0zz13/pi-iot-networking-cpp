#include <nktest.hpp>

#include "nk/packet.hpp"

using namespace nk;

namespace {
const MacAddr kMacA = *MacAddr::parse("b8:27:eb:01:02:03");
const MacAddr kMacB = *MacAddr::parse("AA:BB:CC:DD:EE:FF");

Bytes ethernet(std::uint16_t type, ByteView payload) {
  return ByteWriter().bytes(kMacB.bytes).bytes(kMacA.bytes).u16(type).bytes(payload).take();
}

// 10.0.0.1 → 10.0.0.2; `options` must be a multiple of 4 bytes.
Bytes ipv4(std::uint8_t protocol, ByteView payload, ByteView options = {}, std::uint16_t fragment = 0) {
  const std::size_t header = 20 + options.size();
  ByteWriter w;
  w.u8(static_cast<std::uint8_t>(0x40 | header / 4)).u8(0);
  w.u16(static_cast<std::uint16_t>(header + payload.size())).u16(7).u16(fragment);
  w.u8(64).u8(protocol).u16(0).u32(0x0A000001).u32(0x0A000002).bytes(options).bytes(payload);
  Bytes packet = w.take();
  const auto sum = internet_checksum(ByteView(packet).first(header));
  packet[10] = static_cast<std::uint8_t>(sum >> 8);
  packet[11] = static_cast<std::uint8_t>(sum);
  return packet;
}

Bytes tcp(std::uint8_t offset, std::uint8_t flags, std::size_t extra) {
  return ByteWriter().u16(1234).u16(80).u32(1).u32(2).u8(static_cast<std::uint8_t>(offset << 4)).u8(flags)
      .u16(1000).u16(0).u16(0).bytes(Bytes(extra)).take();
}

Ipv4Header parse_ip(ByteView data) { ByteReader r(data); return Ipv4Header::parse(r); }
}  // namespace

TEST_CASE("MacAddr parses and prints") {
  CHECK_EQ(kMacA.to_string(), "b8:27:eb:01:02:03");
  CHECK_EQ(kMacB.to_string(), "aa:bb:cc:dd:ee:ff");
  CHECK(kMacA != kMacB);
  CHECK(kMacB < kMacA);
  for (const char* bad : {"", "b8:27:eb:01:02", "b8:27:eb:01:02:0", "b8-27-eb-01-02-03", "b8:27:eb:01:02:0g",
                          "b8:27:eb:01:02:03:", "b8:27:eb:01:02: 3", "-8:27:eb:01:02:03", "b8:27:eb:01:0203:"})
    CHECK(!MacAddr::parse(bad));
}

TEST_CASE("internet_checksum: known values, odd lengths, carries") {
  const Bytes rfc1071{0x00, 0x01, 0xf2, 0x03, 0xf4, 0xf5, 0xf6, 0xf7};
  CHECK_EQ(internet_checksum(rfc1071), 0x220d);
  const Bytes header{0x45, 0x00, 0x00, 0x73, 0x00, 0x00, 0x40, 0x00, 0x40, 0x11,
                     0x00, 0x00, 0xc0, 0xa8, 0x00, 0x01, 0xc0, 0xa8, 0x00, 0xc7};
  CHECK_EQ(internet_checksum(header), 0xb861);
  CHECK_EQ(internet_checksum({}), 0xFFFF);
  CHECK_EQ(internet_checksum(Bytes{0x12}), 0xFFFF - 0x1200);
  CHECK_EQ(internet_checksum(Bytes{0x12, 0x34, 0x56}), internet_checksum(Bytes{0x12, 0x34, 0x56, 0x00}));
  CHECK_EQ(internet_checksum(Bytes(300000, 0xFF)), 0);  // would overflow a 32-bit sum
}

TEST_CASE("build_icmp_echo is valid for even and odd payloads") {
  for (std::string_view payload : {"", "a", "ab", "abc", "hello Pi"}) {
    const Bytes ping = build_icmp_echo(0x1234, 0xFFFE, as_bytes(payload));
    CHECK_EQ(ping.size(), 8 + payload.size());
    ByteReader r(ping);
    const auto icmp = IcmpHeader::parse(r);
    CHECK_EQ(int(icmp.type), 8);
    CHECK_EQ(int(icmp.code), 0);
    CHECK_EQ(icmp.id, 0x1234);
    CHECK_EQ(icmp.seq, 0xFFFE);
    CHECK_EQ(to_text(r.bytes(r.remaining())), payload);
    if (payload.size() % 2 == 0) CHECK_EQ(internet_checksum(ping), 0);
    Bytes padded = ping;
    padded.resize((ping.size() + 1) / 2 * 2);
    CHECK_EQ(internet_checksum(padded), 0);
  }
}

TEST_CASE("Ipv4Header reads all fields and skips options") {
  const Bytes options{1, 1, 1, 0};
  const Bytes packet = ipv4(17, Bytes(5), options, 0x4000);
  ByteReader r(packet);
  const auto ip = Ipv4Header::parse(r);
  CHECK_EQ(int(ip.ihl), 6);
  CHECK_EQ(ip.header_length(), 24u);
  CHECK_EQ(ip.total_length, 29);
  CHECK_EQ(ip.payload_length(), 5u);
  CHECK_EQ(r.position(), 24u);
  CHECK_EQ(ip.id, 7);
  CHECK(ip.dont_fragment && !ip.more_fragments && !ip.is_fragment());
  CHECK_EQ(int(ip.ttl), 64);
  CHECK_EQ(int(ip.protocol), 17);
  CHECK_EQ(ip.src.to_string(), "10.0.0.1");
  CHECK_EQ(ip.dst.to_string(), "10.0.0.2");
  CHECK_EQ(internet_checksum(ByteView(packet).first(24)), 0);
}

TEST_CASE("Ipv4Header rejects lengths that lie") {
  const Bytes good = ipv4(6, Bytes(10));
  auto with = [&](std::size_t at, std::uint8_t value) { Bytes b = good; b[at] = value; return b; };
  CHECK_THROWS(parse_ip(with(0, 0x65)), ParseError);  // version 6
  CHECK_THROWS(parse_ip(with(0, 0x44)), ParseError);  // ihl 4
  CHECK_THROWS(parse_ip(with(0, 0x4F)), ParseError);  // ihl 15: options beyond the end
  CHECK_THROWS(parse_ip(with(0, 0x48)), ParseError);  // ihl 8 = 32 bytes, total_length 30
  CHECK_THROWS(parse_ip(with(3, 19)), ParseError);    // total_length inside the header
  CHECK_THROWS(parse_ip(with(3, 31)), ParseError);    // one byte more than we have
  CHECK_EQ(parse_ip(with(3, 20)).payload_length(), 0u);
  for (std::size_t n = 0; n < good.size(); ++n) CHECK_THROWS(parse_ip(ByteView(good).first(n)), ParseError);
}

TEST_CASE("TcpHeader honours the data offset") {
  const Bytes with_options = tcp(8, TcpHeader::kSyn, 12 + 3);
  ByteReader r(with_options);
  const auto h = TcpHeader::parse(r);
  CHECK_EQ(h.src_port, 1234);
  CHECK_EQ(h.dst_port, 80);
  CHECK_EQ(h.seq, 1u);
  CHECK_EQ(h.ack, 2u);
  CHECK_EQ(r.remaining(), 3u);
  auto parse = [](const Bytes& b) { ByteReader in(b); return TcpHeader::parse(in); };
  CHECK_THROWS(parse(tcp(4, 0, 40)), ParseError);
  CHECK_THROWS(parse(tcp(15, 0, 39)), ParseError);
  CHECK_EQ(int(parse(tcp(15, 0, 40)).data_offset), 15);
}

TEST_CASE("UdpHeader checks its length") {
  auto parse = [](std::uint16_t length, std::size_t payload) {
    const Bytes b = ByteWriter().u16(53).u16(9999).u16(length).u16(0).bytes(Bytes(payload)).take();
    ByteReader r(b);
    return UdpHeader::parse(r);
  };
  CHECK_EQ(parse(8, 0).length, 8);
  CHECK_EQ(parse(12, 4).dst_port, 9999);
  CHECK_THROWS(parse(7, 0), ParseError);
  CHECK_THROWS(parse(13, 4), ParseError);
}

TEST_CASE("describe_frame") {
  auto ip = [](std::uint8_t protocol, const Bytes& payload, std::uint16_t fragment = 0) {
    return describe_frame(ethernet(0x0800, ipv4(protocol, payload, {}, fragment)));
  };
  CHECK_EQ(ip(6, tcp(5, TcpHeader::kSyn | TcpHeader::kAck, 12)), "TCP 10.0.0.1:1234 > 10.0.0.2:80 [SYN ACK] 12 bytes");
  CHECK_EQ(ip(17, ByteWriter().u16(53).u16(9999).u16(10).u16(0).text("hi").take()),
           "UDP 10.0.0.1:53 > 10.0.0.2:9999 2 bytes");
  CHECK_EQ(ip(1, build_icmp_echo(7, 1, {})), "ICMP 10.0.0.1 > 10.0.0.2 echo request id=7 seq=1");
  CHECK_EQ(ip(1, {3, 1, 0, 0, 0, 0, 0, 0}), "ICMP 10.0.0.1 > 10.0.0.2 type 3 code 1");
  CHECK_EQ(ip(2, {}), "IPv4 10.0.0.1 > 10.0.0.2 protocol 2");
  CHECK_EQ(ip(17, {1, 2, 3}, 185), "IPv4 10.0.0.1 > 10.0.0.2 fragment at byte 1480");
  CHECK_EQ(describe_frame(ethernet(0x0806, {})), "ARP b8:27:eb:01:02:03 > aa:bb:cc:dd:ee:ff");
  CHECK_EQ(describe_frame(ethernet(0x86DD, {})), "IPv6 b8:27:eb:01:02:03 > aa:bb:cc:dd:ee:ff");
  CHECK_EQ(describe_frame(ethernet(0x88CC, {})), "type 0x88cc b8:27:eb:01:02:03 > aa:bb:cc:dd:ee:ff");
  CHECK_THROWS(describe_frame(Bytes(13)), ParseError);
}

TEST_CASE("describe_frame ignores Ethernet padding") {
  Bytes frame = ethernet(0x0800, ipv4(6, tcp(5, TcpHeader::kAck, 0)));
  frame.resize(60);
  CHECK_EQ(describe_frame(frame), "TCP 10.0.0.1:1234 > 10.0.0.2:80 [ACK] 0 bytes");
}

TEST_CASE("describe_frame survives random bytes") {
  std::uint32_t random = 1;
  const Bytes good = ethernet(0x0800, ipv4(6, tcp(5, 2, 20)));
  for (int round = 0; round < 20000; ++round) {
    Bytes frame = good;
    for (int flips = 0; flips < 4; ++flips) {
      random = random * 1664525 + 1013904223;
      frame[12 + (random >> 8) % (frame.size() - 12)] = static_cast<std::uint8_t>(random >> 24);
    }
    frame.resize((random >> 4) % (frame.size() + 1));
    try { (void)describe_frame(frame); } catch (const ParseError&) {}
  }
}

TEST_MAIN()
