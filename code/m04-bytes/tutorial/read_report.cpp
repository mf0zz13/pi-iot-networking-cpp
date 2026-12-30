// Decodes a six-byte report, shows its lamp bits on the breadboard, and builds the next report.
//   read_report 07 01 2c 8d ff 38
//   read_report count
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <iomanip>
#include <iostream>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "nk/gpio.hpp"

// ---------- step 1: hex text -> bytes ----------

unsigned hex_digit(char c) {
  if (c >= '0' && c <= '9') return static_cast<unsigned>(c - '0');
  if (c >= 'a' && c <= 'f') return static_cast<unsigned>(c - 'a' + 10);
  if (c >= 'A' && c <= 'F') return static_cast<unsigned>(c - 'A' + 10);
  throw std::invalid_argument(std::string("not a hex digit: ") + c);
}

std::uint8_t hex_byte(std::string_view text) {
  if (text.size() != 2) throw std::invalid_argument("write each byte as two hex digits, like 07");
  return static_cast<std::uint8_t>(hex_digit(text[0]) << 4 | hex_digit(text[1]));
}

// ---------- step 2: a byte -> eight visible bits ----------

std::string bits(std::uint8_t value) {
  std::string text;
  for (int place = 7; place >= 0; --place) {
    text += ((value >> place) & 1) != 0 ? '1' : '0';
    if (place == 4) text += ' ';
  }
  return text;
}

void print_bytes(std::span<const std::uint8_t> bytes) {
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    std::cout << "  byte " << i << "   " << std::hex << std::setw(2) << std::setfill('0')
              << int{bytes[i]} << std::dec << std::setfill(' ') << "   " << bits(bytes[i]) << "\n";
  }
}

// ---------- step 3: three bits -> three LEDs ----------

std::unique_ptr<nk::OutputPin> open_led(unsigned line, const std::string& name) {
  const char* sim = std::getenv("NK_SIM");   // null if the variable is not set
  if (sim != nullptr && std::string_view(sim) == "1") {
    return std::make_unique<nk::FakeOutput>(name, true);
  }
  return std::make_unique<nk::GpioOutput>(line);
}

class Lamps {
 public:
  Lamps() : red_(open_led(17, "red")), yellow_(open_led(27, "yellow")), green_(open_led(22, "green")) {}
  ~Lamps() {
    try {
      off();   // also when an exception ends the program early
    } catch (const std::exception&) {
      // a destructor must not throw, and off() has tried all three
    }
  }
  Lamps(const Lamps&) = delete;
  Lamps& operator=(const Lamps&) = delete;

  void show(unsigned value) {
    red_->set((value & 0b100) != 0);
    yellow_->set((value & 0b010) != 0);
    green_->set((value & 0b001) != 0);
  }

  // If one LED fails, the others still get their request. Only then is the failure reported.
  void off() {
    std::string problem;
    for (nk::OutputPin* led : {red_.get(), yellow_.get(), green_.get()}) {
      try {
        led->set(false);
      } catch (const std::exception& e) {
        problem += std::string(problem.empty() ? "" : "; ") + e.what();
      }
    }
    if (!problem.empty()) throw std::runtime_error("cannot switch off: " + problem);
  }

 private:
  std::unique_ptr<nk::OutputPin> red_, yellow_, green_;
};

// ---------- step 4: six bytes -> named values ----------

struct Report {
  unsigned node = 0;
  std::uint16_t number = 0;
  bool alarm = false;
  unsigned retries = 0;
  unsigned lamps = 0;
  std::int16_t temperature = 0;   // hundredths of a degree Celsius
};

Report decode(std::span<const std::uint8_t> bytes) {
  // ---------- step 5: check before the first index ----------
  if (bytes.size() != 6) {
    throw std::runtime_error("a report has 6 bytes, this has " + std::to_string(bytes.size()));
  }
  Report report;
  report.node = bytes[0];
  report.number = static_cast<std::uint16_t>(bytes[1] << 8 | bytes[2]);
  report.alarm = (bytes[3] & 0x80) != 0;
  report.retries = (bytes[3] >> 3) & 0x0F;
  report.lamps = bytes[3] & 0x07;
  report.temperature = static_cast<std::int16_t>(bytes[4] << 8 | bytes[5]);
  return report;
}

void print_report(const Report& report) {
  std::cout << "node " << report.node << ", report " << report.number << "\n"
            << "alarm " << (report.alarm ? "yes" : "no") << ", retries " << report.retries
            << ", lamps " << report.lamps << "\n"
            << "temperature " << std::fixed << std::setprecision(2) << report.temperature / 100.0
            << " C\n";
}

// ---------- step 6: named values -> six bytes ----------

std::vector<std::uint8_t> encode(const Report& report) {
  const unsigned status = (report.alarm ? 0x80u : 0u) | (report.retries & 0x0F) << 3 |
                          (report.lamps & 0x07);
  const auto temperature = static_cast<std::uint16_t>(report.temperature);
  return {static_cast<std::uint8_t>(report.node),
          static_cast<std::uint8_t>(report.number >> 8),
          static_cast<std::uint8_t>(report.number),
          static_cast<std::uint8_t>(status),
          static_cast<std::uint8_t>(temperature >> 8),
          static_cast<std::uint8_t>(temperature)};
}

int run(int argc, char** argv) {
  using namespace std::chrono_literals;

  if (argc == 2 && std::string_view(argv[1]) == "count") {
    Lamps lamps;
    for (unsigned value = 0; value < 8; ++value) {
      std::cout << value << " = " << bits(static_cast<std::uint8_t>(value)) << std::endl;
      lamps.show(value);
      std::this_thread::sleep_for(1s);
    }
    lamps.off();
    return 0;
  }

  std::vector<std::uint8_t> bytes;
  for (int i = 1; i < argc; ++i) bytes.push_back(hex_byte(argv[i]));
  print_bytes(bytes);

  Report report = decode(bytes);
  print_report(report);

  Lamps lamps;
  lamps.show(report.lamps);
  std::this_thread::sleep_for(3s);
  lamps.off();

  report.number = static_cast<std::uint16_t>(report.number + 1);
  report.alarm = false;
  report.retries = 0;
  std::cout << "next report:\n";
  print_bytes(encode(report));
  return 0;
}

int main(int argc, char** argv) {
  try {
    const int result = run(argc, argv);
    std::cout << std::flush;
    if (!std::cout) throw std::runtime_error("cannot write to standard output");
    return result;
  } catch (const std::exception& problem) {
    std::cerr << "read_report: " << problem.what() << "\n";
    return 1;
  }
}
