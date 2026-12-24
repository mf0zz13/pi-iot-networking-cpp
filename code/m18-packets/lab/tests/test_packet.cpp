#include <nktest.hpp>

#include "frames.hpp"
#include "nk/packet.hpp"

using namespace nk;
using frames::from_ip;
using frames::from_transport;
using frames::with;

namespace {

// Parses one header and also reports where the reader stands afterwards.
template <class Header> struct Parsed { Header header; std::size_t position; };
template <class Header> Parsed<Header> parse(const Bytes& data) {
  ByteReader in(data);
  const Header header = Header::parse(in);
  return {header, in.position()};
}

template <class Header> void must_refuse(const Bytes& data, const std::string& why) {
  try {
    parse<Header>(data);
  } catch (const ParseError&) {
    return;
  }
  throw nktest::Failure{"no ParseError, although " + why};
}

template <class Header> void must_refuse_every_cut(const Bytes& data, std::size_t shortest) {
  for (std::size_t size = 0; size < shortest; ++size)
    must_refuse<Header>(Bytes(data.begin(), data.begin() + static_cast<std::ptrdiff_t>(size)),
                        "only the first " + std::to_string(size) + " bytes are there");
}

}  // namespace

TEST_CASE("TODO 1: MacAddr::parse reads upper and lower case") {
  const auto mac = MacAddr::parse("dc:A6:32:4b:07:1E");
  CHECK(mac.has_value());
  CHECK_EQ(mac->to_string(), "dc:a6:32:4b:07:1e");
  CHECK_EQ(int(mac->bytes[0]), 0xdc);
  CHECK_EQ(int(mac->bytes[5]), 0x1e);
}

TEST_CASE("TODO 1: MacAddr::parse refuses everything else") {
  for (const char* bad : {"", "dc:a6:32:4b:07", "dc:a6:32:4b:07:1", "dc-a6-32-4b-07-1e", "dc:a6:32:4b:07:1g",
                          "dc:a6:32:4b:07:1e:", "dc:a6:32:4b:07: e", "-c:a6:32:4b:07:1e", "dc:a6:32:4b:7:01e"})
    if (MacAddr::parse(bad)) throw nktest::Failure{"accepted \"" + std::string(bad) + "\""};
}

TEST_CASE("TODO 2: EthernetHeader, destination first") {
  const auto [eth, position] = parse<EthernetHeader>(frames::arp_request);
  CHECK_EQ(eth.dst.to_string(), "ff:ff:ff:ff:ff:ff");
  CHECK_EQ(eth.src.to_string(), "a4:c3:f0:5d:88:21");
  CHECK_EQ(eth.ether_type, EthernetHeader::kArp);
  CHECK_EQ(position, 14u);
  must_refuse_every_cut<EthernetHeader>(frames::arp_request, 14);
}

TEST_CASE("TODO 3: Ipv4Header, every field") {
  const auto [ip, position] = parse<Ipv4Header>(from_ip(frames::echo_request));
  CHECK_EQ(int(ip.ihl), 5);
  CHECK_EQ(int(ip.tos), 0);
  CHECK_EQ(ip.total_length, 84);
  CHECK_EQ(ip.id, 0x7e9f);
  CHECK(ip.dont_fragment);
  CHECK(!ip.more_fragments);
  CHECK_EQ(ip.fragment_offset, 0);
  CHECK_EQ(int(ip.ttl), 64);
  CHECK_EQ(int(ip.protocol), 1);
  CHECK_EQ(ip.checksum, 0x3870);
  CHECK_EQ(ip.src.to_string(), "192.168.1.23");
  CHECK_EQ(ip.dst.to_string(), "192.168.1.50");
  CHECK_EQ(ip.payload_length(), 64u);
  CHECK_EQ(position, 20u);
  CHECK_EQ(int(parse<Ipv4Header>(from_ip(frames::unreachable)).header.tos), 0xc0);
}

TEST_CASE("TODO 3: Ipv4Header, fragments count in bytes") {
  // Flags and offset 0x20b9: more fragments, 185 units of 8 bytes.
  const Bytes middle = with(with(from_ip(frames::udp_hi), 6, 0x20), 7, 0xb9);
  const Ipv4Header ip = parse<Ipv4Header>(middle).header;
  CHECK(!ip.dont_fragment);
  CHECK(ip.more_fragments);
  CHECK_EQ(ip.fragment_offset, 1480);
  CHECK(ip.is_fragment());
}

TEST_CASE("TODO 3: Ipv4Header skips options") {
  // 24 bytes of header (ihl 6), then a payload of 2 bytes.
  const Bytes packet = ByteWriter().u8(0x46).u8(0).u16(26).u16(1).u16(0).u8(9).u8(17).u16(0)
      .u32(0x0a000001).u32(0x0a000002).u32(0x01010100).u16(0xbeef).take();
  const auto [ip, position] = parse<Ipv4Header>(packet);
  CHECK_EQ(ip.header_length(), 24u);
  CHECK_EQ(ip.payload_length(), 2u);
  CHECK_EQ(position, 24u);
}

TEST_CASE("TODO 3: Ipv4Header refuses lengths that lie") {
  const Bytes good = from_ip(frames::udp_hi);   // 31 bytes: 20 of header, 11 of payload
  must_refuse<Ipv4Header>(with(good, 0, 0x65), "the version is 6");
  must_refuse<Ipv4Header>(with(good, 0, 0x44), "the header claims only 16 bytes");
  must_refuse<Ipv4Header>(with(good, 0, 0x4f), "the header claims 60 bytes and only 31 exist");
  must_refuse<Ipv4Header>(with(good, 3, 19), "total length 19 is smaller than the header");
  must_refuse<Ipv4Header>(with(good, 3, 32), "total length says 32 and only 31 bytes exist");
  CHECK_EQ(parse<Ipv4Header>(with(good, 3, 20)).header.payload_length(), 0u);
  must_refuse_every_cut<Ipv4Header>(good, good.size());
}

TEST_CASE("TODO 4: TcpHeader, fields and options") {
  const auto [syn, position] = parse<TcpHeader>(from_transport(frames::tcp_syn));
  CHECK_EQ(syn.src_port, 39764);
  CHECK_EQ(syn.dst_port, 9000);
  CHECK_EQ(syn.seq, 2904233165u);
  CHECK_EQ(syn.ack, 0u);
  CHECK_EQ(int(syn.data_offset), 10);
  CHECK_EQ(int(syn.flags), int(TcpHeader::kSyn));
  CHECK_EQ(syn.window, 64240);
  CHECK_EQ(syn.checksum, 0x83c8);
  CHECK_EQ(syn.urgent, 0);
  CHECK_EQ(position, 40u);
  CHECK_EQ(parse<TcpHeader>(from_transport(frames::tcp_data)).position, 32u);
}

TEST_CASE("TODO 4: TcpHeader refuses a bad header length") {
  const Bytes good = from_transport(frames::tcp_syn);   // 40 bytes, all of them header
  must_refuse<TcpHeader>(with(good, 12, 0x40), "the header claims only 16 bytes");
  must_refuse<TcpHeader>(with(good, 12, 0xb0), "the header claims 44 bytes and only 40 exist");
  must_refuse_every_cut<TcpHeader>(good, 40);
}

TEST_CASE("TODO 5: UdpHeader, fields and length") {
  const Bytes good = from_transport(frames::udp_hi);   // 11 bytes: 8 of header, 3 of data
  const auto [udp, position] = parse<UdpHeader>(good);
  CHECK_EQ(udp.src_port, 52694);
  CHECK_EQ(udp.dst_port, 9001);
  CHECK_EQ(udp.length, 11);
  CHECK_EQ(udp.checksum, 0x83b6);
  CHECK_EQ(position, 8u);
  CHECK_EQ(parse<UdpHeader>(with(good, 5, 8)).header.length, 8);
  must_refuse<UdpHeader>(with(good, 5, 7), "length 7 is smaller than the header");
  must_refuse<UdpHeader>(with(good, 5, 12), "length says 12 and only 11 bytes exist");
  must_refuse_every_cut<UdpHeader>(good, good.size());
}

TEST_CASE("TODO 6: internet_checksum creates and verifies") {
  Bytes header = from_ip(frames::echo_request);
  header.resize(20);
  CHECK_EQ(internet_checksum(header), 0);   // intact, checksum included
  CHECK_EQ(internet_checksum(with(with(header, 10, 0), 11, 0)), 0x3870);
  CHECK(internet_checksum(with(header, 8, 63)) != 0);
}

TEST_CASE("TODO 6: internet_checksum, odd lengths and many carries") {
  CHECK_EQ(internet_checksum({}), 0xffff);
  CHECK_EQ(internet_checksum(Bytes{0x12}), 0xedff);
  CHECK_EQ(internet_checksum(Bytes{0x12, 0x34, 0x56}), internet_checksum(Bytes{0x12, 0x34, 0x56, 0x00}));
  // A first fold can produce a new carry: 0x1ffff becomes 0x10000 and must be folded again.
  CHECK_EQ(internet_checksum(Bytes{0xff, 0xff, 0xff, 0xff, 0x00, 0x01}), 0xfffe);
  CHECK_EQ(internet_checksum(Bytes(300000, 0xff)), 0);
}

TEST_CASE("TODO 7: build_icmp_echo") {
  for (const std::string_view payload : {"", "a", "sentinel"}) {
    const Bytes ping = build_icmp_echo(0x1234, 7, as_bytes(payload));
    CHECK_EQ(ping.size(), 8 + payload.size());
    const auto [icmp, position] = parse<IcmpHeader>(ping);
    CHECK_EQ(int(icmp.type), 8);
    CHECK_EQ(int(icmp.code), 0);
    CHECK_EQ(icmp.id, 0x1234);
    CHECK_EQ(icmp.seq, 7);
    CHECK_EQ(to_text(ByteView(ping).subspan(position)), payload);
    CHECK_EQ(internet_checksum(ping), 0);
  }
}

TEST_CASE("TODO 8: describe_frame, the recorded frames") {
  CHECK_EQ(describe_frame(frames::arp_request), "ARP a4:c3:f0:5d:88:21 > ff:ff:ff:ff:ff:ff");
  CHECK_EQ(describe_frame(frames::echo_request), "ICMP 192.168.1.23 > 192.168.1.50 echo request id=10511 seq=1");
  CHECK_EQ(describe_frame(frames::unreachable), "ICMP 192.168.1.50 > 192.168.1.23 type 3 code 3");
  CHECK_EQ(describe_frame(frames::tcp_syn), "TCP 192.168.1.50:39764 > 192.168.1.23:9000 [SYN] 0 bytes");
  CHECK_EQ(describe_frame(frames::tcp_data), "TCP 192.168.1.50:39764 > 192.168.1.23:9000 [PSH ACK] 11 bytes");
  CHECK_EQ(describe_frame(frames::udp_hi), "UDP 192.168.1.50:52694 > 192.168.1.23:9001 3 bytes");
}

TEST_CASE("TODO 8: describe_frame, other protocols and fragments") {
  CHECK_EQ(describe_frame(with(frames::udp_hi, 23, 2)), "IPv4 192.168.1.50 > 192.168.1.23 protocol 2");
  // A later fragment has no UDP header. Its first bytes must not be read as ports.
  const Bytes later = with(with(frames::udp_hi, 20, 0x00), 21, 0xb9);
  CHECK_EQ(describe_frame(later), "IPv4 192.168.1.50 > 192.168.1.23 fragment at byte 1480");
  const Bytes first = with(frames::udp_hi, 20, 0x20);
  CHECK_EQ(describe_frame(first), "IPv4 192.168.1.50 > 192.168.1.23 fragment at byte 0");
}

TEST_CASE("TODO 8: describe_frame does not count Ethernet padding") {
  // An acknowledgement without data, 54 bytes, padded with zeros to 60 as on a real cable.
  const Bytes tcp = ByteWriter().u16(9000).u16(39764).u32(1).u32(2).u8(0x50).u8(0x10).u16(64).u16(0).u16(0).take();
  const Bytes ack = ByteWriter().bytes(ByteView(frames::tcp_syn).first(14)).u8(0x45).u8(0).u16(40).u16(1).u16(0)
      .u8(64).u8(6).u16(0).u32(0xc0a80117).u32(0xc0a80132).bytes(tcp).bytes(Bytes(6)).take();
  CHECK_EQ(ack.size(), 60u);
  CHECK_EQ(describe_frame(ack), "TCP 192.168.1.23:9000 > 192.168.1.50:39764 [ACK] 0 bytes");
}

TEST_CASE("TODO 8: describe_frame refuses damaged frames and never crashes") {
  for (const Bytes& frame : {frames::echo_request, frames::tcp_data, frames::udp_hi}) {
    for (std::size_t size = 0; size < frame.size(); ++size)
      CHECK_THROWS(describe_frame(ByteView(frame).first(size)), ParseError);
    // Any byte may hold any value: a text or a ParseError are both fine, everything else is not.
    for (std::size_t at = 0; at < frame.size(); ++at)
      for (const int value : {0x00, 0x0f, 0x40, 0x4f, 0xff}) {
        try {
          describe_frame(with(frame, at, static_cast<std::uint8_t>(value)));
        } catch (const ParseError&) {
        }
      }
  }
  // The IP packet is complete, but its TCP header claims more bytes than the packet has.
  CHECK_THROWS(describe_frame(with(frames::tcp_syn, 46, 0xf0)), ParseError);
}

TEST_MAIN()
