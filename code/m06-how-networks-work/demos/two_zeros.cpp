// One formula, two zeros: the compiler can see the first, and has to read the second at run time.
// The shift by 32 is undefined, so what you see is what YOUR compiler did today, and no promise.
#include <cstdint>
#include <iomanip>
#include <iostream>

std::uint32_t obvious_mask(unsigned prefix) { return ~std::uint32_t{0} << (32 - prefix); }

int main() {
  const volatile unsigned hidden = 0;   // volatile: read it when the program runs, assume nothing
  std::cout << std::hex << std::setfill('0')
            << "known in advance  " << std::setw(8) << obvious_mask(0) << "\n"
            << "read at run time  " << std::setw(8) << obvious_mask(hidden) << "\n";
}
