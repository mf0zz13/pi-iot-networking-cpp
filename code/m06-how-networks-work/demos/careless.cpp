// Reads one part of an address the careless way, and shows what gets through.
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <string>
#include <string_view>

// Digit by digit: ten times what we have, plus the new digit. The rest is wrong on purpose.
std::string careless(std::string_view text) {
  std::uint32_t value = 0;
  for (const char c : text) {
    if (c < '0' || c > '9') break;
    value = value * 10 + static_cast<std::uint32_t>(c - '0');
  }
  if (value > 255) return "refused";   // too late: by now the number may have wrapped round
  return std::to_string(value);
}

struct Example {
  std::string_view text;
  std::string_view right;
};

int main() {
  std::cout << "text          careless   right\n";
  for (const Example& e : {Example{"168", "168"}, Example{"256", "refused"}, Example{"4294967297", "refused"},
                           Example{"010", "refused"}, Example{"", "refused"}, Example{"12x", "12, and x is left"}}) {
    const std::string quoted = '"' + std::string(e.text) + '"';
    std::cout << std::left << std::setw(14) << quoted << std::setw(11) << careless(e.text) << e.right << "\n";
  }
}
