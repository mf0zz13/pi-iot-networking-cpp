// Every byte twice: as hex, and as the character it would be if it were text.
//   text_bytes           the porch report with a name behind it
//   text_bytes "hi C"    your own text
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

// The sixteen hex digits in order, so that a nibble can be used as the index.
constexpr std::string_view digits = "0123456789abcdef";

std::string to_hex(std::uint8_t b) {
  std::string text;
  text += digits[b >> 4];
  text += digits[b & 0x0F];
  return text;
}

char printable(std::uint8_t b) {
  const bool shows_something = b >= 0x20 && b <= 0x7E;  // from the space to the tilde
  return shows_something ? static_cast<char>(b) : '.';
}

int main(int argc, char** argv) {
  std::vector<std::uint8_t> bytes{0x07, 0x01, 0x2C, 0x8D, 0xFF, 0x38, 0x05, 'p', 'o', 'r', 'c', 'h'};
  if (argc == 2) {
    const std::string_view text = argv[1];
    bytes.assign(text.begin(), text.end());
  }
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    std::cout << std::setw(3) << i << "   " << to_hex(bytes[i]) << "   " << printable(bytes[i]) << "\n";
  }
  return 0;
}
