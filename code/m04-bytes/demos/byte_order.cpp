// Lesson 4 — how one number lies in memory, and how we put it on the wire.
#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <span>

void show(const char* label, std::span<const std::uint8_t> bytes) {
  std::cout << std::left << std::setw(22) << label << std::right << std::hex << std::setfill('0');
  for (const std::uint8_t b : bytes) std::cout << " " << std::setw(2) << int{b};
  std::cout << std::dec << std::setfill(' ') << "\n";
}

int main() {
  const std::uint32_t number = 0x0A0B0C0D;

  // memcpy copies the bytes exactly as they lie in memory.
  std::array<std::uint8_t, 4> memory{};
  std::memcpy(memory.data(), &number, sizeof number);
  show("in this CPU's memory:", memory);

  // Shifting asks for "the top 8 bits of the VALUE". Memory order plays no part.
  const std::array<std::uint8_t, 4> wire{
      static_cast<std::uint8_t>(number >> 24), static_cast<std::uint8_t>(number >> 16),
      static_cast<std::uint8_t>(number >> 8), static_cast<std::uint8_t>(number)};
  show("written with shifts:", wire);

  std::cout << "this CPU is " << (std::endian::native == std::endian::little ? "little" : "big")
            << "-endian\n\n";

  // What a receiver gets when it copies wire bytes straight into a number.
  const std::array<std::uint8_t, 2> sequence{0x01, 0x2C};
  std::uint16_t copied = 0;
  std::memcpy(&copied, sequence.data(), sizeof copied);
  std::cout << "01 2c copied:  " << copied << "\n";
  std::cout << "01 2c shifted: " << (sequence[0] << 8 | sequence[1]) << "\n";
}
