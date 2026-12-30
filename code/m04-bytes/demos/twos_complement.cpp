// Negative numbers: one pattern of bits, two readings.
#include <cstdint>
#include <iomanip>
#include <iostream>

// Reads the lowest four bits as a signed number, as on paper: if the top bit is set, the
// pattern stands for 16 less than it seems.
int signed4(unsigned pattern) {
  const int value = static_cast<int>(pattern & 0x0F);
  return (pattern & 0x08) != 0 ? value - 16 : value;
}

int main() {
  std::cout << "4 bits   unsigned   signed\n";
  for (const unsigned p : {0x0u, 0x1u, 0x7u, 0x8u, 0x9u, 0xEu, 0xFu}) {
    std::cout << "  0x" << std::hex << p << std::dec << std::setw(12) << p << std::setw(9)
              << signed4(p) << "\n";
  }

  // The compiler knows this rule for whole types: 8, 16, 32 and 64 bits.
  const std::uint16_t raw = 0xFF38;
  std::cout << "\nff38 as uint16_t:  " << raw << "\n";
  std::cout << "ff38 as int16_t:   " << static_cast<std::int16_t>(raw) << "\n";

  // It does not know it for odd widths. In a larger type, the sign bit of four bits is not on top.
  const std::uint16_t four_bits = 0xE;
  std::cout << "e as int16_t:      " << static_cast<std::int16_t>(four_bits) << "   (wrong)\n";
  std::cout << "e as 4 bits:       " << signed4(four_bits) << "\n\n";

  // Shifting a negative number down copies its sign bit. That rounds down, and / rounds toward 0.
  const int hundredths = -200;
  std::cout << "-200 >> 4:         " << (hundredths >> 4) << "\n";
  std::cout << "-200 / 16:         " << hundredths / 16 << "\n";
  return 0;
}
