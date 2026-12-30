// bench_check: tries the whole circuit with YOUR nk/gpio.hpp.
// It lights the LEDs one by one, then lets the button walk through them. A held button is not
// quiet: the 5 seconds begin when you let go.
// There is nothing to change in this file.
#include <poll.h>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "nk/gpio.hpp"

using namespace std::chrono_literals;
using std::chrono::steady_clock;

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
    std::optional<std::uint64_t> down_ns;  // empty: no press is going on
    auto deadline = steady_clock::now() + 5s;
    for (;;) {
      const auto left = std::chrono::ceil<std::chrono::milliseconds>(deadline - steady_clock::now());
      if (!down_ns && left <= 0ms) break;
      pollfd waiter{button->fd(), POLLIN, 0};
      const int timeout = down_ns ? -1 : static_cast<int>(left.count());  // -1: as long as it takes
      if (poll(&waiter, 1, timeout) < 0 && errno != EINTR) nk::throw_errno("poll");
      while (const auto event = button->read_event()) {
        if (event->pressed) {
          leds[next]->set(true);
          down_ns = event->timestamp_ns;
        } else if (down_ns) {
          leds[next]->set(false);
          std::cout << "held for " << (event->timestamp_ns - *down_ns) / 1'000'000 << " ms" << std::endl;
          next = (next + 1) % leds.size();
          down_ns.reset();
        }  // else: it was down before we asked for the pin. That press is not ours
        deadline = steady_clock::now() + 5s;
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
