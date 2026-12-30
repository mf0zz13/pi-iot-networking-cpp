// Three values packed into one status byte, and taken out again.
#include <iomanip>
#include <iostream>
#include <string>

//   bit    7      6 5 4 3     2 1 0
//        alarm    retries     lamps (red = 4, yellow = 2, green = 1)
constexpr unsigned alarm_shift = 7;
constexpr unsigned retries_shift = 3;
constexpr unsigned retries_mask = 0x0F;  // four bits wide, AFTER shifting down
constexpr unsigned lamps_mask = 0x07;    // three bits wide, already at the bottom

void unpack(const std::string& what, unsigned status) {
  std::cout << std::left << std::setw(22) << what << std::hex << std::right << std::setfill('0')
            << std::setw(2) << status << std::dec << std::setfill(' ')
            << "   alarm " << (status >> alarm_shift)
            << ", retries " << ((status >> retries_shift) & retries_mask)
            << ", lamps " << (status & lamps_mask) << "\n";
}

unsigned pack(bool alarm, unsigned retries, unsigned lamps) {
  return (alarm ? 1u : 0u) << alarm_shift | (retries & retries_mask) << retries_shift |
         (lamps & lamps_mask);
}

int main() {
  const unsigned status = 0x8D;
  unpack("the porch report", status);
  std::cout << "retries, mask forgotten: " << (status >> retries_shift) << "\n\n";

  unpack("pack(true, 1, 5)", pack(true, 1, 5));
  unpack("20 retries, no mask", 20u << retries_shift);
  unpack("20 retries, masked", pack(false, 20, 0));
  return 0;
}
