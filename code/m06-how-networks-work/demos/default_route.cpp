// Finds the router (the "default gateway") the way the kernel knows it: /proc/net/route.
#include <charconv>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>

// "0101A8C0" -> 0x0101A8C0. The whole text must be hex digits, otherwise there is no answer.
std::optional<std::uint32_t> parse_hex(std::string_view text) {
  std::uint32_t value = 0;
  const char* const end = text.data() + text.size();
  const auto [stopped_at, error] = std::from_chars(text.data(), end, value, 16);
  if (error != std::errc{} || stopped_at != end) return std::nullopt;
  return value;
}

// The kernel stores an address in network byte order, then prints those four bytes as if they
// were one number on this little-endian CPU. So the FIRST part of the address is the LOWEST byte.
std::string address_text(std::uint32_t raw) {
  return std::to_string(raw & 0xFF) + '.' + std::to_string(raw >> 8 & 0xFF) + '.' +
         std::to_string(raw >> 16 & 0xFF) + '.' + std::to_string(raw >> 24);
}

int main() {
  std::ifstream table("/proc/net/route");
  std::string line;
  std::getline(table, line);   // the first line holds the column titles

  bool found = false;
  while (std::getline(table, line)) {
    std::istringstream columns(line);
    std::string interface, destination, gateway;
    columns >> interface >> destination >> gateway;

    if (destination != "00000000") continue;   // 0.0.0.0 here means "everything else"
    const auto raw = parse_hex(gateway);
    if (!raw) continue;
    std::cout << "everything else goes to " << address_text(*raw) << " through " << interface
              << "   (file says " << gateway << ")\n";
    found = true;
  }
  if (!found) std::cout << "no router known: only the local network is reachable\n";
}
