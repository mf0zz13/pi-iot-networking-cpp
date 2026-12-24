// The question every machine asks before it sends: is that address on my own network?
#include <bitset>
#include <cstdint>
#include <iostream>
#include <string>

// Four numbers become one 32-bit number. The first one is the most significant.
std::uint32_t make_address(std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t d) {
  return a << 24 | b << 16 | c << 8 | d;
}

std::string bits(std::uint32_t value) {
  std::string text = std::bitset<32>(value).to_string();
  for (std::size_t position : {24u, 16u, 8u}) text.insert(position, " ");
  return text;
}

void decide(const std::string& name, std::uint32_t mine, std::uint32_t target, std::uint32_t mask) {
  const bool same = (mine & mask) == (target & mask);
  std::cout << name << "\n  target " << bits(target) << "\n  & mask " << bits(target & mask) << "\n  -> "
            << (same ? "same network: deliver directly" : "other network: give it to the router") << "\n";
}

int main() {
  const std::uint32_t pi = make_address(192, 168, 1, 50);
  const std::uint32_t mask = 0xFFFFFF00;   // /24: 24 ones, then 8 zeros

  std::cout << "Pi       " << bits(pi) << "\nmask     " << bits(mask) << "\nnetwork  " << bits(pi & mask)
            << "\n\n";
  decide("laptop 192.168.1.23", pi, make_address(192, 168, 1, 23), mask);
  decide("server 203.0.113.10", pi, make_address(203, 0, 113, 10), mask);
}
