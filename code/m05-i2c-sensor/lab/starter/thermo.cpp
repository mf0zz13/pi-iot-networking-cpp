// lab_thermo: your headers at work on the breadboard. Complete; nothing to do here.
//   lab_thermo [COUNT]    print COUNT readings, four per second; the green LED blinks along
//   lab_thermo regs       show the four registers of the TMP102
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <iomanip>
#include <iostream>
#include <string_view>
#include <thread>

#include "nk/bench.hpp"

int show_registers(nk::I2cBus& bus) {
  for (std::uint8_t reg = 0; reg < 4; ++reg) {
    const nk::Bytes bytes = bus.read_register(0x48, reg, 2);   // may throw, so print afterwards
    std::cout << "register " << int{reg} << ":  " << nk::hexdump(bytes);
  }
  return 0;
}

int show_readings(nk::Bench& bench, int count) {
  using namespace std::chrono_literals;
  for (int i = 0; i < count; ++i) {
    const nk::Reading r = bench.temperature->read();
    std::cout << r.unix_ms << "  " << r.metric << "  " << std::fixed << std::setprecision(4) << r.value
              << " " << r.unit << std::endl;
    bench.green->set(true);
    std::this_thread::sleep_for(50ms);
    bench.green->set(false);
    std::this_thread::sleep_for(200ms);
  }
  return 0;
}

int main(int argc, char** argv) {
  try {
    nk::Bench bench = nk::open_bench();
    if (argc > 1 && std::string_view(argv[1]) == "regs") return show_registers(*bench.bus);
    return show_readings(bench, argc > 1 ? std::atoi(argv[1]) : 8);
  } catch (const std::exception& problem) {
    std::cerr << "lab_thermo: " << problem.what() << "\n";
    return 1;
  }
}
