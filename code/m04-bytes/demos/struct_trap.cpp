// Why the memory of a struct is not a message.
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <iostream>

struct Report {
  std::uint8_t node;
  std::uint16_t number;
  std::uint8_t status;
  std::int16_t temperature;
};

int main() {
  std::cout << "bytes we designed:  6\n";
  std::cout << "sizeof(Report):     " << sizeof(Report) << "\n";
  std::cout << "node at             " << offsetof(Report, node) << "\n";
  std::cout << "number at           " << offsetof(Report, number) << "\n";
  std::cout << "status at           " << offsetof(Report, status) << "\n";
  std::cout << "temperature at      " << offsetof(Report, temperature) << "\n\n";

  Report report;
  std::memset(&report, 0xEE, sizeof report);   // as if this memory had been used before
  report.node = 7;
  report.number = 300;
  report.status = 0x8D;
  report.temperature = -200;

  std::array<std::uint8_t, sizeof(Report)> raw{};
  std::memcpy(raw.data(), &report, sizeof report);
  std::cout << "the struct's bytes:" << std::hex << std::setfill('0');
  for (const std::uint8_t b : raw) std::cout << " " << std::setw(2) << int{b};
  std::cout << "\nthe message:        07 01 2c 8d ff 38\n";
  return 0;
}
