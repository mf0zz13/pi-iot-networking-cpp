// Lesson 1 — the same number written three ways: decimal, hex and binary.
#include <iomanip>
#include <iostream>
#include <string>

// Eight characters of '0' and '1', with a gap in the middle so that each group of four
// lines up with one hex digit.
std::string to_binary(unsigned value) {
  std::string text;
  for (unsigned place = 128; place > 0; place = place / 2) {
    if (value >= place) {
      text += '1';
      value = value - place;
    } else {
      text += '0';
    }
    if (place == 16) text += ' ';
  }
  return text;
}

void show(unsigned value) {
  std::cout << std::setw(7) << std::dec << value
            << "   0x" << std::hex << std::setw(2) << std::setfill('0') << value
            << std::setfill(' ') << "   " << to_binary(value) << "\n";
}

int main(int argc, char** argv) {
  std::cout << "decimal   hex    binary\n";
  if (argc == 1) {
    for (unsigned value : {0u, 1u, 5u, 9u, 10u, 15u, 16u, 44u, 141u, 255u}) show(value);
    return 0;
  }
  for (int i = 1; i < argc; ++i) {
    // Base 0 means: decide from the text. "0x2c" is hex, "44" is decimal.
    const unsigned long value = std::stoul(argv[i], nullptr, 0);
    if (value > 255) {
      std::cerr << argv[i] << " does not fit in one byte (0..255)\n";
      return 1;
    }
    show(static_cast<unsigned>(value));
  }
}
