// The same function runs with fake pins and with real ones.
//   toggle         check it with fakes
//   toggle real    then try it on the breadboard
#include <poll.h>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string_view>

#include "nk/gpio.hpp"

using namespace std::chrono_literals;
using std::chrono::steady_clock;

// The logic: every press switches the LED over. It knows the two interfaces, and nothing
// about pins, chips or the kernel.
void toggle_on_press(nk::InputPin& button, nk::OutputPin& led) {
  while (const auto event = button.read_event()) {
    if (event->pressed) led.set(!led.get());
  }
}

bool works_with_fakes() {
  nk::FakeInput button;
  nk::FakeOutput led("green", true);
  button.press();
  button.release();
  toggle_on_press(button, led);
  const bool after_one = led.get();
  button.press();
  button.release();
  button.press();  // still held down
  toggle_on_press(button, led);
  std::cout << "set() was called " << led.history().size() << " times\n";
  return after_one && led.get() && led.history().size() == 3;
}

void run_on_real_pins() {
  nk::GpioInput button(23);
  nk::GpioOutput led(22);
  std::cout << "press the button; 10 quiet seconds end the program" << std::endl;
  auto deadline = steady_clock::now() + 10s;
  for (;;) {
    const auto left = std::chrono::ceil<std::chrono::milliseconds>(deadline - steady_clock::now());
    if (left <= 0ms) break;
    pollfd waiter{button.fd(), POLLIN, 0};
    const int ready = poll(&waiter, 1, static_cast<int>(left.count()));
    if (ready < 0 && errno != EINTR) nk::throw_errno("poll");
    if (ready > 0) {
      toggle_on_press(button, led);
      deadline = steady_clock::now() + 10s;
    }
  }
  led.set(false);
}

bool simulated() {
  const char* value = std::getenv("NK_SIM");
  return value != nullptr && std::string_view(value) == "1";
}

int main(int argc, char** argv) {
  try {
    if (!works_with_fakes()) {
      std::cout << "the logic is wrong, so I leave the real pins alone\n";
      return 1;
    }
    std::cout << "the logic is right\n";
    if (argc > 1 && std::string_view(argv[1]) == "real") {
      if (simulated()) {
        std::cerr << "toggle: NK_SIM=1 is set, so I leave the real pins alone\n";
        return 2;
      }
      run_on_real_pins();
    }
  } catch (const std::exception& e) {
    std::cerr << "toggle: " << e.what() << "\n";
    return 1;
  }
  return 0;
}
