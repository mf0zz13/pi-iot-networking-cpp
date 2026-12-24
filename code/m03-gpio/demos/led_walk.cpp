// Lights the three LEDs one after the other, so you can compare the board with the text.
#include <chrono>
#include <iostream>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include "nk/gpio.hpp"

struct Wire {
  std::string color;
  unsigned gpio;        // the number that software uses
  unsigned header_pin;  // the place where the wire is plugged in
};

int main() {
  const std::vector<Wire> wires{{"red", 17, 11}, {"yellow", 27, 13}, {"green", 22, 15}};
  try {
    for (const Wire& wire : wires) {
      nk::GpioOutput led(wire.gpio);
      led.set(true);
      std::cout << "GPIO" << wire.gpio << " (header pin " << wire.header_pin << "): the "
                << wire.color << " LED is on" << std::endl;
      std::this_thread::sleep_for(std::chrono::seconds(2));
      led.set(false);
    }
  } catch (const std::system_error& e) {
    std::cerr << "led_walk: " << e.what() << "\n";
    return 1;
  }
  std::cout << "all off\n";
  return 0;
}
