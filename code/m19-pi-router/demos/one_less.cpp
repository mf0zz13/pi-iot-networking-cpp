// A router lowers the TTL by one. What must happen to the checksum? Three answers, two of them wrong.
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <string>

#include "nk/bytes.hpp"
#include "nk/packet.hpp"

constexpr std::size_t kTtl = 8, kChecksum = 10;   // byte offsets in the IPv4 header

// 0 means intact.
void check(const std::string& what, nk::ByteView header) {
  std::cout << "  " << std::left << std::setw(34) << what << std::right << std::hex << std::setfill('0')
            << std::setw(4) << nk::internet_checksum(header) << std::setfill(' ') << std::dec << "\n";
}

void compute_again(nk::Bytes& header) {
  header[kChecksum] = header[kChecksum + 1] = 0;
  const std::uint16_t sum = nk::internet_checksum(header);
  header[kChecksum] = static_cast<std::uint8_t>(sum >> 8);
  header[kChecksum + 1] = static_cast<std::uint8_t>(sum & 0xFF);
}

int main() {
  // The header from module 06: TTL 0x40, protocol 06, checksum a46c
  const nk::Bytes original{0x45, 0x00, 0x00, 0x3f, 0x98, 0x67, 0x40, 0x00, 0x40, 0x06,
                           0xa4, 0x6c, 0xc0, 0xa8, 0x01, 0x32, 0xcb, 0x00, 0x71, 0x0a};
  std::cout << "a healthy header\n";
  check("as it arrived", original);
  nk::Bytes packet = original;
  --packet[kTtl];
  check("TTL lowered, nothing else", packet);
  compute_again(packet);
  check("TTL lowered, checksum recomputed", packet);

  std::cout << "a header that was damaged on the way\n";
  nk::Bytes damaged = original;
  damaged[19] ^= 0x01;   // one bit of the destination address
  check("as it arrived", damaged);
  --damaged[kTtl];
  compute_again(damaged);
  check("TTL lowered, checksum recomputed", damaged);
}
