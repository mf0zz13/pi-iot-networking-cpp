// One source file, two answers: plain char has no sign on a Pi and has one on a PC.
#include <cstdint>
#include <iostream>
#include <string>
#include <type_traits>

int main() {
  std::cout << "plain char here is " << (std::is_signed_v<char> ? "SIGNED" : "UNSIGNED") << "\n";

  // Four bytes, as if they came from a file: temperature ff 38, then report number 01 c8.
  const std::string received = "\xFF\x38\x01\xC8";
  std::cout << "byte ff, kept in a char:   " << static_cast<int>(received[0]) << "\n\n";

  std::cout << "built from plain char\n";
  std::cout << "  temperature ff 38:       " << (received[0] << 8 | received[1]) << "\n";
  std::cout << "  report no.  01 c8:       " << (received[2] << 8 | received[3]) << "\n\n";

  // The cure: turn each char into a std::uint8_t first. Then every machine agrees.
  const auto byte = [&](std::size_t i) { return static_cast<std::uint8_t>(received[i]); };
  const auto temperature = static_cast<std::uint16_t>(byte(0) << 8 | byte(1));
  const auto number = static_cast<std::uint16_t>(byte(2) << 8 | byte(3));
  std::cout << "built from std::uint8_t\n";
  std::cout << "  temperature, as int16_t: " << static_cast<std::int16_t>(temperature) << "\n";
  std::cout << "  report number:           " << number << "\n";
  return 0;
}
