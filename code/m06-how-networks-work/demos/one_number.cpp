// Four numbers with dots between them are only a way of writing one number of 32 bits.
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <string>

// The first part is the most significant one, as in every number that people write.
std::uint32_t join(std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t d) {
  return a << 24 | b << 16 | c << 8 | d;
}

void show(const std::string& text, std::uint32_t value) {
  std::cout << std::left << std::setw(15) << text << std::right << "0x" << std::hex << std::setfill('0')
            << std::setw(8) << value << std::dec << std::setfill(' ') << std::setw(12) << value << "\n";
}

int main() {
  const std::uint32_t pi = join(192, 168, 1, 50);
  show("192.168.1.50", pi);
  show("192.168.1.51", pi + 1);
  show("127.0.0.1", join(127, 0, 0, 1));

  // Which address comes first in a sorted list? Text and number disagree.
  const std::string nine = "10.0.0.9", ten = "10.0.0.10";
  std::cout << std::boolalpha << "as text,    " << nine << " < " << ten << ": " << (nine < ten) << "\n"
            << "as numbers, " << nine << " < " << ten << ": " << (join(10, 0, 0, 9) < join(10, 0, 0, 10))
            << "\n";
}
