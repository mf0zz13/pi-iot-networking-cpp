// A chip is a small table of numbered registers, and it remembers which number was named last.
//   drawers        one program talks to the chip
//   drawers two    two programs talk to it at the same time
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <map>
#include <string_view>
#include <vector>

using Bytes = std::vector<std::uint8_t>;

// Plays the TMP102, with the values that its registers have after power-up, in a warm room.
class PretendChip {
 public:
  // The first byte names a register. If more bytes follow, they are stored there.
  void write(const Bytes& message) {
    pointer_ = message.at(0);
    if (message.size() > 1) registers_[pointer_] = Bytes(message.begin() + 1, message.end());
  }

  // Sends what the named register holds.
  Bytes read() const {
    const auto found = registers_.find(pointer_);
    if (found == registers_.end()) return {0xFF, 0xFF};   // our own rule for a drawer that isn't there
    return found->second;
  }

 private:
  std::map<std::uint8_t, Bytes> registers_{
      {0x00, {0x17, 0x50}}, {0x01, {0x60, 0xA0}}, {0x02, {0x4B, 0x00}}, {0x03, {0x50, 0x00}}};
  std::uint8_t pointer_ = 0x00;
};

void show(std::string_view what, const Bytes& bytes) {
  std::cout << std::left << std::setw(27) << what << std::right << std::hex << std::setfill('0');
  for (const std::uint8_t b : bytes) std::cout << ' ' << std::setw(2) << int{b};
  std::cout << std::dec << std::setfill(' ') << "\n";
}

void one_program() {
  PretendChip chip;
  chip.write({0x01});
  show("name 1, read", chip.read());
  show("read again, naming nothing", chip.read());
  chip.write({0x00});
  show("name 0, read", chip.read());
  chip.write({0x02, 0x19, 0x00});
  show("write 19 00 into 2, read", chip.read());
  chip.write({0x09});
  show("name 9, read", chip.read());
}

void two_programs() {
  PretendChip chip;
  chip.write({0x00});   // program A names the temperature ...
  chip.write({0x01});   // ... and program B gets in between
  show("B wanted 1, and reads", chip.read());
  show("A wanted 0, and reads", chip.read());
}

int main(int argc, char** argv) {
  if (argc > 1 && std::string_view(argv[1]) == "two") {
    two_programs();
  } else {
    one_program();
  }
}
