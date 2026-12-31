// The obvious formula for a mask, tried on every kind of prefix. One of them breaks it.
//   edge_of_the_shift [PREFIX...]     without arguments: 24 20 31 32 0
#include <charconv>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <string_view>
#include <vector>

// Correct for 1 to 32. For 0 it shifts a 32-bit number by 32, and C++ promises nothing for that.
std::uint32_t obvious_mask(unsigned prefix) { return ~std::uint32_t{0} << (32 - prefix); }

int main(int argc, char** argv) {
  std::vector<unsigned> prefixes;
  for (int i = 1; i < argc; ++i) {
    const std::string_view text = argv[i];
    unsigned prefix = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), prefix);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size() || prefix > 32) {
      std::cerr << "usage: edge_of_the_shift [PREFIX...]     each from 0 to 32\n";
      return 2;
    }
    prefixes.push_back(prefix);
  }
  if (prefixes.empty()) prefixes = {24, 20, 31, 32, 0};

  std::cout << "prefix  host bits  obvious mask\n";
  for (const unsigned prefix : prefixes) {
    std::cout << "/" << std::left << std::setw(7) << prefix << std::setw(11) << 32 - prefix << std::right
              << std::hex << std::setfill('0') << std::setw(8) << obvious_mask(prefix) << std::dec
              << std::setfill(' ') << "\n";
  }
}
