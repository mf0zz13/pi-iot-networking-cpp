// Module 06 skipped over these 20 bytes. Here is every field of them, and one lie.
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <string>

#include "nk/bytes.hpp"
#include "nk/ipv4.hpp"

// The first 34 bytes of the frame from module 06: Ethernet header, then IPv4 header.
const nk::Bytes captured{
    0x3c, 0x84, 0x6a, 0x10, 0x22, 0x01, 0xdc, 0xa6, 0x32, 0x4b, 0x07, 0x1e, 0x08, 0x00,
    0x45, 0x00, 0x00, 0x3f, 0x98, 0x67, 0x40, 0x00, 0x40, 0x06,
    0xa4, 0x6c, 0xc0, 0xa8, 0x01, 0x32, 0xcb, 0x00, 0x71, 0x0a};

void show(const std::string& name, const std::string& value) {
  std::cout << "  " << std::left << std::setw(16) << name << value << "\n";
}

int main() {
  try {
    nk::ByteReader in(captured);
    in.bytes(12);   // two MAC addresses, seen in lesson 1
    std::cout << std::hex << "ether type 0x" << in.u16() << std::dec << "\n";

    const std::uint8_t first = in.u8();   // two values share this byte
    const std::size_t header_length = (first & 0x0F) * std::size_t{4};
    show("version", std::to_string(first >> 4));
    show("header length", std::to_string(header_length));
    show("priority", std::to_string(in.u8()));
    const std::size_t total_length = in.u16();
    show("total length", std::to_string(total_length));
    show("id", std::to_string(in.u16()));

    const std::uint16_t fragment = in.u16();   // three flag bits, then 13 bits of offset
    show("don't fragment", (fragment & 0x4000) != 0 ? "yes" : "no");
    show("more fragments", (fragment & 0x2000) != 0 ? "yes" : "no");
    show("offset", std::to_string((fragment & 0x1FFF) * 8));

    show("ttl", std::to_string(in.u8()));
    show("protocol", std::to_string(in.u8()));
    show("checksum", std::to_string(in.u16()));
    show("from", nk::Ipv4Addr{in.u32()}.to_string());
    show("to", nk::Ipv4Addr{in.u32()}.to_string());

    std::cout << "payload: " << total_length - header_length << " bytes\n";

    const std::size_t lie = 16;   // what if the sender had written this as total length?
    std::cout << "payload if total length says 16: " << lie - header_length << " bytes\n";
  } catch (const nk::ParseError& error) {
    std::cerr << "damaged frame: " << error.what() << "\n";
    return 1;
  }
}
