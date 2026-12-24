// Lesson 4 — decode the TMP102's two bytes, for temperatures your room will never have.
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <map>
#include <vector>

// A chip made of memory: register number -> the bytes stored in it.
class PretendChip {
 public:
  void set(std::uint8_t reg, std::vector<std::uint8_t> value) { registers_[reg] = value; }

  std::vector<std::uint8_t> read(std::uint8_t reg) const {
    const auto found = registers_.find(reg);
    if (found == registers_.end()) return {0xFF, 0xFF};   // nobody pulls the wire low: all ones
    return found->second;
  }

 private:
  std::map<std::uint8_t, std::vector<std::uint8_t>> registers_;
};

void explain(const std::vector<std::uint8_t>& two) {
  const int joined = two[0] << 8 | two[1];   // high byte first
  const int steps = joined >> 4;             // the number sits in the upper 12 bits
  const int value = steps >= 2048 ? steps - 4096 : steps;   // bit 11 is the sign bit

  std::cout << std::hex << std::setfill('0') << std::setw(2) << int{two[0]} << " " << std::setw(2)
            << int{two[1]} << "   " << std::setw(3) << steps << std::dec << std::setfill(' ')
            << std::setw(8) << steps << std::setw(8) << value << std::setw(12) << value * 0.0625
            << std::setw(14) << steps * 0.0625 << "\n";
}

int main() {
  PretendChip chip;
  std::cout << "bytes   >>4  as read  signed   degrees C  sign ignored\n";
  const std::vector<std::vector<std::uint8_t>> samples = {
      {0x17, 0x50}, {0x19, 0x00}, {0x00, 0x10}, {0x00, 0x00}, {0xFF, 0xF0}, {0xF6, 0x00}};
  for (const std::vector<std::uint8_t>& sample : samples) {
    chip.set(0x00, sample);
    explain(chip.read(0x00));
  }
  std::cout << "a register that does not exist:\n";
  explain(chip.read(0x09));
}
