// The first nine ticks of an I2C message: seven address bits, one direction bit, and the tick
// in which a chip can say "that's me".
#include <cstdint>
#include <iostream>
#include <vector>

enum class Direction { Write = 0, Read = 1 };

std::uint8_t first_byte(std::uint8_t address, Direction direction) {
  return static_cast<std::uint8_t>(address << 1 | static_cast<int>(direction));
}

// Every chip on the bus hears the byte. The one that finds its own address pulls the wire low.
bool somebody_pulls_low(std::uint8_t byte, const std::vector<std::uint8_t>& chips) {
  for (const std::uint8_t own_address : chips) {
    if (own_address == byte >> 1) return true;
  }
  return false;
}

void call(std::uint8_t address, Direction direction, const std::vector<std::uint8_t>& chips) {
  const std::uint8_t byte = first_byte(address, direction);
  std::cout << "0x" << std::hex << int{address} << (direction == Direction::Read ? " read    " : " write   ");
  for (int place = 7; place >= 0; --place) {
    if (place == 0) std::cout << ' ';   // set the direction bit apart
    std::cout << ((byte >> place) & 1);
  }
  std::cout << "   0x" << int{byte} << std::dec << "   "
            << (somebody_pulls_low(byte, chips) ? "0, a chip answers" : "1, nobody there") << "\n";
}

int main() {
  const std::vector<std::uint8_t> breadboard{0x48};   // our only I2C chip
  std::cout << "call         bits        byte   9th tick\n";
  call(0x48, Direction::Write, breadboard);
  call(0x48, Direction::Read, breadboard);
  call(0x49, Direction::Write, breadboard);
}
