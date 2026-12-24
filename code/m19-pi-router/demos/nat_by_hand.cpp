// What a home router does to a UDP packet on its way out, and to the answer on its way in.
// No network needed: the packets are built, changed and checked in memory.
#include <cstdint>
#include <iostream>
#include <map>
#include <string>

#include "nk/bytes.hpp"
#include "nk/ipv4.hpp"
#include "nk/packet.hpp"

struct Endpoint {
  std::uint32_t ip;
  std::uint16_t port;
};

constexpr std::size_t kIpSum = 10, kSender = 12, kReceiver = 16;   // offsets in the IP header
constexpr std::size_t kUdp = 20, kSenderPort = 20, kReceiverPort = 22, kUdpSum = 26;

std::uint16_t get16(const nk::Bytes& p, std::size_t at) {
  return static_cast<std::uint16_t>(p[at] << 8 | p[at + 1]);
}
void put16(nk::Bytes& p, std::size_t at, std::uint16_t v) {
  p[at] = static_cast<std::uint8_t>(v >> 8);
  p[at + 1] = static_cast<std::uint8_t>(v & 0xFF);
}

// Repairs a checksum after one 16-bit number that it covers went from `before` to `after`.
void repair(nk::Bytes& p, std::size_t checksum_at, std::uint16_t before, std::uint16_t after) {
  std::uint32_t sum = (~get16(p, checksum_at) & 0xFFFF) + (~before & 0xFFFF) + after;
  while (sum > 0xFFFF) sum = (sum & 0xFFFF) + (sum >> 16);
  put16(p, checksum_at, static_cast<std::uint16_t>(~sum));
}

// The addresses are covered by TWO checksums: that of the IP header and that of UDP, which adds
// the addresses in so that a misdelivered datagram is noticed. The port is only in the second.
void rewrite(nk::Bytes& p, std::size_t ip_at, std::size_t port_at, Endpoint to) {
  const std::uint16_t new_ip[] = {static_cast<std::uint16_t>(to.ip >> 16),
                                  static_cast<std::uint16_t>(to.ip & 0xFFFF)};
  for (std::size_t half = 0; half < 2; ++half) {
    const std::size_t at = ip_at + 2 * half;
    repair(p, kIpSum, get16(p, at), new_ip[half]);
    repair(p, kUdpSum, get16(p, at), new_ip[half]);
    put16(p, at, new_ip[half]);
  }
  repair(p, kUdpSum, get16(p, port_at), to.port);
  put16(p, port_at, to.port);
}

// 0 if the UDP checksum is right. The sum covers addresses, protocol, length, then the datagram.
std::uint16_t udp_check(const nk::Bytes& p) {
  const nk::ByteView view(p);
  const auto length = static_cast<std::uint16_t>(p.size() - kUdp);
  return nk::internet_checksum(
      nk::ByteWriter().bytes(view.subspan(kSender, 8)).u16(17).u16(length).bytes(view.subspan(kUdp)).take());
}

nk::Bytes udp_packet(Endpoint from, Endpoint to, std::string_view text) {
  const auto udp_length = static_cast<std::uint16_t>(8 + text.size());
  nk::Bytes p = nk::ByteWriter()
                    .u8(0x45).u8(0).u16(static_cast<std::uint16_t>(20 + udp_length))
                    .u16(1).u16(0x4000).u8(64).u8(17).u16(0).u32(from.ip).u32(to.ip)
                    .u16(from.port).u16(to.port).u16(udp_length).u16(0).text(text).take();
  put16(p, kIpSum, nk::internet_checksum(nk::ByteView(p).first(20)));
  put16(p, kUdpSum, udp_check(p));
  return p;
}

void show(const std::string& where, const nk::Bytes& p) {
  // describe_frame wants an Ethernet frame, so we put an empty frame header in front.
  const nk::Bytes frame = nk::ByteWriter().bytes(nk::Bytes(12)).u16(0x0800).bytes(p).take();
  const bool intact = nk::internet_checksum(nk::ByteView(p).first(20)) == 0 && udp_check(p) == 0;
  std::cout << where << nk::describe_frame(frame) << (intact ? "  checksums ok" : "  DAMAGED") << "\n";
}

int main() {
  const Endpoint pi{nk::Ipv4Addr::parse("192.168.1.50")->value, 40000};
  const Endpoint laptop{nk::Ipv4Addr::parse("192.168.1.23")->value, 40000};
  const Endpoint server{nk::Ipv4Addr::parse("203.0.113.10")->value, 9001};
  const std::uint32_t public_ip = nk::Ipv4Addr::parse("198.51.100.7")->value;

  std::map<std::uint16_t, Endpoint> table;   // public port -> who is behind it
  std::uint16_t next_port = 61000;

  for (const Endpoint& inside : {pi, laptop}) {
    nk::Bytes packet = udp_packet(inside, server, "temp=21.50\n");
    show("inside   ", packet);
    table[next_port] = inside;
    rewrite(packet, kSender, kSenderPort, {public_ip, next_port++});
    show("outside  ", packet);
  }

  nk::Bytes answer = udp_packet(server, {public_ip, 61001}, "ok\n");
  show("answer   ", answer);
  rewrite(answer, kReceiver, kReceiverPort, table.at(61001));
  show("inside   ", answer);

  const nk::Bytes stranger = udp_packet(server, {public_ip, 61002}, "hello?\n");
  show("stranger ", stranger);
  std::cout << (table.contains(61002) ? "delivered\n" : "nobody asked: dropped\n");
}
