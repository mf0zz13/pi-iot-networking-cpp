// Lesson 4 — why a struct in memory is not a message.
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <iostream>

struct Report {
  std::uint8_t node;
  std::uint16_t sequence;
  std::uint8_t status;
  std::int16_t temperature;
};

int main() {
  std::cout << "bytes we designed:  6\n";
  std::cout << "sizeof(Report):     " << sizeof(Report) << "\n";
  std::cout << "sequence starts at  " << offsetof(Report, sequence) << "\n";
  std::cout << "temperature at      " << offsetof(Report, temperature) << "\n";

  Report report;
  std::memset(&report, 0xEE, sizeof report);   // pretend this memory held something else before
  report.node = 7;
  report.sequence = 300;
  report.status = 0x8D;
  report.temperature = -200;

  std::array<std::uint8_t, sizeof(Report)> raw{};
  std::memcpy(raw.data(), &report, sizeof report);
  std::cout << "the struct's bytes:";
  for (const std::uint8_t b : raw) {
    std::cout << " " << std::hex << std::setw(2) << std::setfill('0') << int{b};
  }
  std::cout << "\nthe bytes we want:  07 01 2c 8d ff 38\n";
}
