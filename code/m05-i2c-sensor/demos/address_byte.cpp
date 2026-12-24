// Lesson 1 — the first nine clock ticks of an I2C message: seven address bits, one direction
// bit, and the tick in which a chip can say "that's me".
#include <cstdint>
#include <iostream>
#include <vector>

enum class Direction { Write = 0, Read = 1 };

std::uint8_t first_byte(std::uint8_t address, Direction direction) {
  return static_cast<std::uint8_t>(address << 1 | static_cast<int>(direction));
}

// The wire is high unless at least one chip pulls it to ground.
bool wire_is_high(const std::vector<bool>& pulls_low) {
  for (const bool pulls : pulls_low) {
    if (pulls) return false;
  }
  return true;
}

void call(std::uint8_t address, Direction direction, const std::vector<std::uint8_t>& chips) {
  const std::uint8_t byte = first_byte(address, direction);
  std::cout << "0x" << std::hex << int{address} << (direction == Direction::Read ? " read    " : " write   ");
  for (int place = 7; place >= 0; --place) {
    if (place == 0) std::cout << ' ';   // set the direction bit apart
    std::cout << ((byte >> place) & 1);
  }
  std::cout << "   0x" << int{byte} << std::dec << "   ";

  // Ninth tick: the Pi lets go of the data wire. Every chip compares the address with its own.
  std::vector<bool> pulls_low;
  for (const std::uint8_t chip : chips) pulls_low.push_back(chip == (byte >> 1));
  std::cout << (wire_is_high(pulls_low) ? "high: nobody there" : "low: a chip answers") << "\n";
}

int main() {
  const std::vector<std::uint8_t> breadboard = {0x48};   // our only I2C chip
  std::cout << "call         bits        byte   9th tick\n";
  call(0x48, Direction::Write, breadboard);
  call(0x48, Direction::Read, breadboard);
  call(0x49, Direction::Write, breadboard);
}
