// The checksum of an IPv4 header, one addition at a time, and what it does not notice.
#include <array>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <utility>

using Header = std::array<std::uint16_t, 10>;   // 20 bytes, already joined into 16-bit numbers

// Adds everything up. Whatever grows out of the top of 16 bits comes back in at the bottom.
std::uint32_t folded_sum(const Header& header, bool explain) {
  std::uint32_t sum = 0;
  for (const std::uint16_t number : header) {
    sum += number;
    if (explain) std::cout << "  + " << std::setw(4) << number << "  =  " << std::setw(5) << sum << "\n";
  }
  while (sum > 0xFFFF) {
    sum = (sum & 0xFFFF) + (sum >> 16);
    if (explain) std::cout << "  carry back  " << std::setw(4) << sum << "\n";
  }
  return sum;
}

std::uint16_t checksum(const Header& header) {
  return static_cast<std::uint16_t>(~folded_sum(header, false));
}

int main() {
  std::cout << std::hex << std::setfill('0');

  // The header from module 06, with 0 where the checksum belongs (the sixth number).
  Header header{0x4500, 0x003f, 0x9867, 0x4000, 0x4006, 0x0000, 0xc0a8, 0x0132, 0xcb00, 0x710a};
  std::cout << "create:\n";
  const std::uint32_t sum = folded_sum(header, true);
  header[5] = static_cast<std::uint16_t>(~sum);
  std::cout << "  flip all bits " << std::setw(4) << header[5] << "\n\n";

  std::cout << "check, intact:          " << std::setw(4) << checksum(header) << "\n";

  Header flipped = header;
  flipped[8] ^= 0x0100;   // one bit of the destination address
  std::cout << "check, one bit flipped: " << std::setw(4) << checksum(flipped) << "\n";

  Header swapped = header;
  std::swap(swapped[7], swapped[9]);   // half of the sender, half of the receiver
  std::cout << "check, two swapped:     " << std::setw(4) << checksum(swapped) << "\n";
}
