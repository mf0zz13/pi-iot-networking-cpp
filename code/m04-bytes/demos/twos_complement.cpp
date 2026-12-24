// Lesson 3 — negative numbers: one bit pattern, two readings.
#include <cstdint>
#include <iomanip>
#include <iostream>

// Read a 4-bit pattern (0..15) as a signed number, exactly as we did on paper:
// if the top bit is set, the pattern stands for 16 less than it seems.
int signed4(unsigned pattern) {
  const int value = static_cast<int>(pattern & 0x0F);
  return (pattern & 0x08) != 0 ? value - 16 : value;
}

int main() {
  std::cout << "4 bits   unsigned   signed\n";
  for (unsigned p : {0x0u, 0x1u, 0x7u, 0x8u, 0x9u, 0xEu, 0xFu}) {
    std::cout << "  0x" << std::hex << p << std::dec << std::setw(12) << p << std::setw(9)
              << signed4(p) << "\n";
  }

  // The compiler knows this rule for whole types: 8, 16, 32 and 64 bits.
  const std::uint16_t raw = 0xFF38;
  std::cout << "\n0xff38 as uint16_t: " << raw << "\n";
  std::cout << "0xff38 as int16_t:  " << static_cast<std::int16_t>(raw) << "\n";

  // It does not know it for odd sizes. A 4-bit -2 stored in a bigger type looks like +14.
  const std::uint16_t four_bits = 0xE;
  std::cout << "0xe as int16_t:     " << static_cast<std::int16_t>(four_bits) << "   (wrong)\n";
  std::cout << "0xe as 4 bits:      " << signed4(four_bits) << "\n";
}
