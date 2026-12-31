// Opens one captured frame, envelope by envelope, until the temperature reading falls out.
#include <cstddef>
#include <iomanip>
#include <iostream>
#include <string>

#include "nk/bytes.hpp"

// 77 bytes, recorded in the practice network on their way from the Pi to the router.
const nk::Bytes captured{
    0x3c, 0x84, 0x6a, 0x10, 0x22, 0x01, 0xdc, 0xa6, 0x32, 0x4b, 0x07, 0x1e, 0x08, 0x00,  // link
    0x45, 0x00, 0x00, 0x3f, 0x98, 0x67, 0x40, 0x00, 0x40, 0x06,                          // internet
    0xa4, 0x6c, 0xc0, 0xa8, 0x01, 0x32, 0xcb, 0x00, 0x71, 0x0a,
    0x97, 0x7e, 0x23, 0x28, 0x96, 0xe7, 0xec, 0x2e, 0x12, 0xd2, 0x46, 0x61, 0x80, 0x18,  // transport
    0x00, 0x3f, 0xfe, 0x16, 0x00, 0x00, 0x01, 0x01, 0x08, 0x0a, 0x9d, 0x8e, 0xa6, 0x77,
    0xee, 0x6a, 0x26, 0xc8,
    0x74, 0x65, 0x6d, 0x70, 0x3d, 0x32, 0x31, 0x2e, 0x35, 0x30, 0x0a};                   // application

void show(const std::string& layer, std::size_t header, std::size_t inside) {
  std::cout << std::left << std::setw(12) << layer << std::right << std::setw(3) << header
            << " bytes of header, " << std::setw(2) << inside << " bytes inside\n";
}

int main() {
  try {
    nk::ByteReader frame(captured);
    std::cout << "frame on the cable: " << frame.remaining() << " bytes\n";

    frame.bytes(14);   // the Ethernet header of our frame has 14 bytes
    show("link", 14, frame.remaining());

    // The header states its own length: the low 4 bits of its first byte, counted in 4-byte units.
    const std::size_t ip_header = (frame.u8() & 0x0F) * 4u;
    frame.bytes(ip_header - 1);   // minus the byte we have already read
    show("internet", ip_header, frame.remaining());

    // The transport header does the same in the HIGH 4 bits of its byte number 12.
    frame.bytes(12);
    const std::size_t tcp_header = (frame.u8() >> 4) * 4u;
    frame.bytes(tcp_header - 13);
    show("transport", tcp_header, frame.remaining());

    std::cout << "application: " << nk::to_text(frame.bytes(frame.remaining()));
  } catch (const nk::ParseError& error) {
    std::cerr << "the frame ends too early: " << error.what() << "\n";
    return 1;
  }
}
