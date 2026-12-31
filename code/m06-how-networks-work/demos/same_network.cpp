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

void show_mine(std::uint32_t mine, std::uint32_t mask) {
  std::cout << "Pi       " << bits(mine) << "\nmask     " << bits(mask) << "\nnetwork  " << bits(mine & mask)
            << "\n\n";
}

int main() {
  const std::uint32_t at_home = make_address(192, 168, 1, 50);
  const std::uint32_t mask_24 = 0xFFFFFF00;   // /24: 24 ones, then 8 zeros
  show_mine(at_home, mask_24);
  decide("laptop 192.168.1.23", at_home, make_address(192, 168, 1, 23), mask_24);
  decide("server 203.0.113.10", at_home, make_address(203, 0, 113, 10), mask_24);

  const std::uint32_t at_work = make_address(10, 20, 16, 5);
  const std::uint32_t mask_20 = 0xFFFFF000;   // /20: 20 ones, then 12 zeros
  std::cout << "\n";
  show_mine(at_work, mask_20);
  decide("printer 10.20.31.9", at_work, make_address(10, 20, 31, 9), mask_20);
  decide("camera 10.20.32.9", at_work, make_address(10, 20, 32, 9), mask_20);
}
