// Opens the bench and says what is really there: real or pretend parts, and which sensor.
#include <exception>
#include <iostream>
#include <system_error>

#include "nk/bench.hpp"

int main() {
  try {
    nk::Bench bench = nk::open_bench();
    std::cout << "LEDs and button: " << (bench.simulated ? "pretend" : "real") << "\n";

    const nk::Reading now = bench.temperature->read();
    std::cout << "sensor:          " << now.metric << ", " << now.value << " " << now.unit << "\n";

    std::cout << "0x48 on the bus: ";
    try {
      bench.bus->read_register(0x48, 0x00, 2);
      std::cout << "answers\n";
    } catch (const std::system_error& problem) {
      std::cout << problem.what() << "\n";
    }
  } catch (const std::exception& problem) {
    std::cerr << "which_bench: " << problem.what() << "\n";
    return 1;
  }
}
