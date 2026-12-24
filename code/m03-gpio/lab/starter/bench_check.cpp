// bench_check: tries the whole circuit with YOUR nk/gpio.hpp.
// It lights the LEDs one by one, then lets the button walk through them.
// There is nothing to change in this file.
#include <poll.h>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "nk/gpio.hpp"

int main() {
  try {
    const char* sim = std::getenv("NK_SIM");
    const bool simulated = sim != nullptr && std::string_view(sim) == "1";
    std::vector<std::unique_ptr<nk::OutputPin>> leds;
    std::unique_ptr<nk::InputPin> button;
    if (simulated) {
      for (const char* name : {"red", "yellow", "green"}) {
        leds.push_back(std::make_unique<nk::FakeOutput>(name, true));
      }
      auto fake = std::make_unique<nk::FakeInput>();
      fake->press();
      fake->release();
      button = std::move(fake);
    } else {
      for (const unsigned line : {17u, 27u, 22u}) leds.push_back(std::make_unique<nk::GpioOutput>(line));
      button = std::make_unique<nk::GpioInput>(23);
    }

    std::cout << "red, yellow, green" << std::endl;
    for (auto& led : leds) {
      led->set(true);
      std::this_thread::sleep_for(std::chrono::milliseconds(700));
      led->set(false);
    }

    std::cout << "now press the button; 5 quiet seconds end the program" << std::endl;
    std::size_t next = 0;
    std::uint64_t down_ns = 0;
    pollfd waiter{button->fd(), POLLIN, 0};
    while (poll(&waiter, 1, 5'000) > 0) {
      while (const auto event = button->read_event()) {
        leds[next]->set(event->pressed);
        if (event->pressed) {
          down_ns = event->timestamp_ns;
        } else {
          std::cout << "held for " << (event->timestamp_ns - down_ns) / 1'000'000 << " ms" << std::endl;
          next = (next + 1) % leds.size();
        }
      }
    }
    for (auto& led : leds) led->set(false);
    std::cout << "all off\n";
  } catch (const std::exception& e) {
    std::cerr << "bench_check: " << e.what() << "\n";
    return 1;
  }
  return 0;
}
