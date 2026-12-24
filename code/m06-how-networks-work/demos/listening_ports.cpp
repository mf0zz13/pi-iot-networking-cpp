// Lists the TCP ports on which some program of this machine is waiting for visitors.
#include <charconv>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>

std::optional<std::uint32_t> parse_hex(std::string_view text) {
  std::uint32_t value = 0;
  const char* const end = text.data() + text.size();
  const auto [stopped_at, error] = std::from_chars(text.data(), end, value, 16);
  if (error != std::errc{} || stopped_at != end) return std::nullopt;
  return value;
}

std::string address_text(std::uint32_t raw) {
  return std::to_string(raw & 0xFF) + '.' + std::to_string(raw >> 8 & 0xFF) + '.' +
         std::to_string(raw >> 16 & 0xFF) + '.' + std::to_string(raw >> 24);
}

int main() {
  std::ifstream table("/proc/net/tcp");
  std::string line;
  std::getline(table, line);   // column titles

  while (std::getline(table, line)) {
    std::istringstream columns(line);
    std::string number, local, remote, state;
    columns >> number >> local >> remote >> state;
    if (state != "0A") continue;   // 0A is the kernel's code for LISTEN

    const std::size_t colon = local.find(':');   // "00000000:0016" is address:port
    if (colon == std::string::npos) continue;
    const auto address = parse_hex(std::string_view(local).substr(0, colon));
    const auto port = parse_hex(std::string_view(local).substr(colon + 1));
    if (!address || !port) continue;
    std::cout << "port " << *port << " on " << address_text(*address) << "   (file says " << local << ")\n";
  }
}
