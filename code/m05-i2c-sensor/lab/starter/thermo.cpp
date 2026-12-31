// lab_thermo: your headers at work on the breadboard. Complete; nothing to do here.
//   lab_thermo [COUNT]    print COUNT readings (8), four per second; the green LED blinks along
//   lab_thermo regs       show the four registers of the TMP102
#include <charconv>
#include <chrono>
#include <cstdint>
#include <exception>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <thread>

#include "nk/bench.hpp"

// The question from module 01: did the output really get out? A full disk must not look like success.
void check_output() {
  if (!std::cout) throw std::runtime_error("cannot write to standard output");
}

int parse_count(std::string_view text) {
  int count = 0;
  const char* const end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, count);
  if (result.ec != std::errc{} || result.ptr != end || count < 1) {
    throw std::invalid_argument("give the number of readings, such as 20, or the word regs");
  }
  return count;
}

int show_registers(nk::I2cBus& bus) {
  for (std::uint8_t reg = 0; reg < 4; ++reg) {
    const nk::Bytes bytes = bus.read_register(0x48, reg, 2);   // may throw, so print afterwards
    std::cout << "register " << int{reg} << ":  " << nk::hexdump(bytes) << std::flush;
    check_output();
  }
  return 0;
}

int show_readings(nk::Bench& bench, int count) {
  using namespace std::chrono_literals;
  for (int i = 0; i < count; ++i) {
    const nk::Reading r = bench.temperature->read();
    std::cout << r.unix_ms << "  " << r.metric << "  " << std::fixed << std::setprecision(4) << r.value
              << " " << r.unit << std::endl;
    check_output();
    bench.green->set(true);
    std::this_thread::sleep_for(50ms);
    bench.green->set(false);
    std::this_thread::sleep_for(200ms);
  }
  return 0;
}

int main(int argc, char** argv) {
  try {
    const bool registers = argc > 1 && std::string_view(argv[1]) == "regs";
    const int count = argc > 1 && !registers ? parse_count(argv[1]) : 8;   // before any pin is taken
    nk::Bench bench = nk::open_bench();
    return registers ? show_registers(*bench.bus) : show_readings(bench, count);
  } catch (const std::exception& problem) {
    std::cerr << "lab_thermo: " << problem.what() << "\n";
    return 1;
  }
}
