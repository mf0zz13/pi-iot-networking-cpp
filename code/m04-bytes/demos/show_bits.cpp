// The same number written three ways: decimal, hex and binary.
//   show_bits                a small table
//   show_bits 0x2c 141 ...   your own numbers, 0 to 255; with 0x in front they are read as hex
#include <charconv>
#include <iomanip>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

// The pencil method: go through the places 128, 64, ... 1. Does it fit? Then subtract it.
std::string to_binary(unsigned value) {
  std::string text;
  for (unsigned place = 128; place > 0; place = place / 2) {
    if (value >= place) {
      text += '1';
      value = value - place;
    } else {
      text += '0';
    }
    if (place == 16) text += ' ';  // a gap, so that each half lines up with one hex digit
  }
  return text;
}

void show(unsigned value) {
  std::cout << std::dec << std::setw(7) << value << "   0x" << std::hex << std::setw(2)
            << std::setfill('0') << value << std::setfill(' ') << "   " << to_binary(value) << "\n";
}

std::optional<unsigned> parse_byte(std::string_view text) {
  int base = 10;
  if (text.starts_with("0x")) {
    text.remove_prefix(2);
    base = 16;
  }
  unsigned value = 0;
  const char* end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, value, base);
  if (result.ec != std::errc{} || result.ptr != end || value > 255) return std::nullopt;
  return value;
}

int main(int argc, char** argv) {
  std::cout << "decimal   hex    binary\n";
  if (argc == 1) {
    for (const unsigned value : {0u, 1u, 5u, 9u, 10u, 15u, 16u, 44u, 141u, 255u}) show(value);
    return 0;
  }
  for (int i = 1; i < argc; ++i) {
    const std::optional<unsigned> value = parse_byte(argv[i]);
    if (!value) {
      std::cerr << "show_bits: '" << argv[i] << "' is not a number from 0 to 255\n";
      return 1;
    }
    show(*value);
  }
  return 0;
}
