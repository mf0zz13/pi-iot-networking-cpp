// Lesson 2 — several small values packed into one status byte.
#include <cstdint>
#include <iomanip>
#include <iostream>

//   bit    7      6 5 4 3     2 1 0
//        alarm    retries     lamps (red = 4, yellow = 2, green = 1)
constexpr std::uint8_t alarm_bit = 0x80;
constexpr unsigned retries_shift = 3;
constexpr std::uint8_t retries_mask = 0x0F;   // four bits wide, AFTER shifting down
constexpr std::uint8_t lamps_mask = 0x07;     // three bits wide

std::uint8_t pack(bool alarm, unsigned retries, unsigned lamps) {
  unsigned status = 0;
  if (alarm) status |= alarm_bit;
  status |= (retries & retries_mask) << retries_shift;
  status |= lamps & lamps_mask;
  return static_cast<std::uint8_t>(status);
}

void show(const char* label, unsigned value) {
  std::cout << std::left << std::setw(26) << label << std::right << "0x" << std::hex
            << std::setw(2) << std::setfill('0') << value << std::setfill(' ') << std::dec << "\n";
}

int main() {
  std::uint8_t status = 0x8D;
  show("status", status);

  std::cout << "alarm    " << ((status & alarm_bit) != 0) << "\n";
  std::cout << "retries  " << ((status >> retries_shift) & retries_mask) << "\n";
  std::cout << "lamps    " << (status & lamps_mask) << "\n\n";

  status |= 0x02;                                    // yellow on
  show("after setting bit 1", status);
  status &= static_cast<std::uint8_t>(~alarm_bit);   // alarm off, everything else kept
  show("after clearing the alarm", status);
  status ^= 0x04;                                    // red changes over
  show("after flipping bit 2", status);

  std::cout << "\n";
  show("packed from 1, 1, 5", pack(true, 1, 5));
  show("retries = 20 is cut off", pack(false, 20, 0));

  std::cout << "\nThe type of ~status is int, not a byte:\n";
  std::cout << "~status                   0x" << std::hex << ~status << "\n";
  show("cast back to one byte", static_cast<std::uint8_t>(~status));
}
