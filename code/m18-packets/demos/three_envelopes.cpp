// What stands behind an IPv4 header? Three recorded packets, three different answers.
#include <cstdint>
#include <iostream>
#include <string>

#include "nk/bytes.hpp"

// Recorded in the practice network. The Ethernet and IPv4 headers (34 bytes) are already removed.
const nk::Bytes tcp_segment{   // the Pi opens a connection to port 9000 of the laptop
    0x9b, 0x54, 0x23, 0x28, 0xad, 0x1b, 0x14, 0xcd, 0x00, 0x00, 0x00, 0x00, 0xa0, 0x02,
    0xfa, 0xf0, 0x83, 0xc8, 0x00, 0x00, 0x02, 0x04, 0x05, 0xb4, 0x04, 0x02, 0x08, 0x0a,
    0xd9, 0x9b, 0x94, 0xe4, 0x00, 0x00, 0x00, 0x00, 0x01, 0x03, 0x03, 0x0a};
const nk::Bytes udp_datagram{  // the Pi sends "hi" and a newline to port 9001 of the laptop
    0xcd, 0xd6, 0x23, 0x29, 0x00, 0x0b, 0x83, 0xb6, 0x68, 0x69, 0x0a};
const nk::Bytes icmp_message{  // the start of a ping from the laptop
    0x08, 0x00, 0x83, 0x8c, 0x29, 0x0f, 0x00, 0x01, 0x27, 0x16, 0x2d, 0x6b};

void show_tcp(nk::ByteReader in) {
  std::cout << "TCP   port " << in.u16();
  std::cout << " to " << in.u16();
  std::cout << ", seq " << in.u32();
  std::cout << ", ack " << in.u32() << "\n";
  const std::size_t header_length = (in.u8() >> 4) * std::size_t{4};
  const std::uint8_t flags = in.u8();
  std::cout << "      header " << header_length << " bytes, flags";
  if (flags & 0x02) std::cout << " SYN";
  if (flags & 0x01) std::cout << " FIN";
  if (flags & 0x04) std::cout << " RST";
  if (flags & 0x08) std::cout << " PSH";
  if (flags & 0x10) std::cout << " ACK";
  std::cout << ", window " << in.u16() << "\n";
}

void show_udp(nk::ByteReader in) {
  std::cout << "UDP   port " << in.u16();
  std::cout << " to " << in.u16();
  std::cout << ", length " << in.u16() << "\n";
  in.u16();   // checksum
  std::cout << "      data: " << nk::to_text(in.bytes(in.remaining()));
}

void show_icmp(nk::ByteReader in) {
  std::cout << "ICMP  type " << int{in.u8()};   // int: a uint8_t would print as a character
  std::cout << ", code " << int{in.u8()};
  in.u16();   // checksum
  std::cout << ", id " << in.u16();
  std::cout << ", seq " << in.u16() << "\n";
}

int main() {
  try {
    show_tcp(nk::ByteReader(tcp_segment));
    show_udp(nk::ByteReader(udp_datagram));
    show_icmp(nk::ByteReader(icmp_message));
  } catch (const nk::ParseError& error) {
    std::cerr << "damaged packet: " << error.what() << "\n";
    return 1;
  }
}
