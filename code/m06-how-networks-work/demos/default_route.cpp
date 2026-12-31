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
  if (!std::getline(table, line)) {   // the first line holds the column titles
    std::cerr << "cannot read /proc/net/route\n";
    return 1;
  }

  bool found = false;
  while (std::getline(table, line)) {
    std::istringstream columns(line);
    std::string interface, destination, gateway, flags, skipped, mask;
    columns >> interface >> destination >> gateway >> flags >> skipped >> skipped >> skipped >> mask;

    // "Everything else" is 0.0.0.0/0: address AND mask are zero. 0.0.0.0/1 is only half of it.
    if (destination != "00000000" || mask != "00000000") continue;
    const auto raw = parse_hex(gateway);
    if (!raw) continue;
    found = true;
    if (*raw == 0) {
      std::cout << "everything else goes straight out through " << interface << ", to no router\n";
    } else {
      std::cout << "everything else goes to " << address_text(*raw) << " through " << interface
                << "   (file says " << gateway << ")\n";
    }
  }
  if (!found) std::cout << "no default route: only what has a line of its own is reachable\n";
}
