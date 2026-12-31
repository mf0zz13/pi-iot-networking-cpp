// Adds up its arguments, with the library in numbers.hpp.
//   total NUMBER...
#include <iostream>

#include "numbers.hpp"

int main(int argc, char** argv) {
  std::int64_t sum = 0;  // 64 bits: many 32-bit numbers fit into it
  for (int i = 1; i < argc; ++i) {
    const auto number = numbers::parse(numbers::trim(argv[i]));
    if (number) {
      sum += *number;
    } else {
      std::cerr << "total: skipped '" << argv[i] << "'\n";
    }
  }
  std::cout << sum << "\n";
  return 0;
}
