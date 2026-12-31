// Decodes the TMP102's two bytes, step by step, as with a pencil.
//   decode           a table, also for temperatures that your room never has
//   decode 17 50     your own two bytes, in hex
#include <charconv>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <optional>
#include <string_view>

void explain(std::uint8_t first, std::uint8_t second) {
  const int joined = first << 8 | second;                   // high byte first
  const int count = joined >> 4;                            // the number sits in the upper 12 bits
  const int steps = count >= 2048 ? count - 4096 : count;   // bit 11 is the sign bit

  std::cout << std::hex << std::setfill('0') << std::setw(2) << int{first} << " " << std::setw(2)
            << int{second} << "   " << std::setw(3) << count << std::dec << std::setfill(' ')
            << std::setw(7) << count << std::setw(8) << steps << std::setw(12) << steps / 16.0
            << std::setw(15) << count / 16.0 << "\n";
}

std::optional<std::uint8_t> parse_hex(std::string_view text) {
  std::uint8_t value = 0;
  const char* const end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, value, 16);
  if (result.ec != std::errc{} || result.ptr != end) return std::nullopt;
  return value;
}

int main(int argc, char** argv) {
  std::optional<std::uint8_t> first, second;
  if (argc == 3) {
    first = parse_hex(argv[1]);
    second = parse_hex(argv[2]);
  }
  if (argc != 1 && !(first && second)) {
    std::cerr << "usage: decode [BYTE BYTE]     two bytes in hex, such as 17 50\n";
    return 2;
  }

  std::cout << "bytes   >>4  count   steps   degrees C   sign ignored\n";
  if (first && second) {
    explain(*first, *second);
    return 0;
  }
  explain(0x17, 0x50);
  explain(0x19, 0x00);
  explain(0x00, 0x10);
  explain(0x00, 0x00);
  explain(0xFF, 0xF0);
  explain(0xF8, 0xA0);
  explain(0xF6, 0x00);
}
