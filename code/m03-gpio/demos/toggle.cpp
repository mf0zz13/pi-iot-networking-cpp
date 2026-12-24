// The same function runs with fake pins and with real ones.
//   toggle         check it with fakes
//   toggle real    then try it on the breadboard
#include <poll.h>
#include <iostream>
#include <string>

#include "nk/gpio.hpp"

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
  pollfd waiter{button.fd(), POLLIN, 0};
  while (poll(&waiter, 1, 10'000) > 0) toggle_on_press(button, led);
  led.set(false);
}

int main(int argc, char** argv) {
  try {
    if (!works_with_fakes()) {
      std::cout << "the logic is wrong, so I leave the real pins alone\n";
      return 1;
    }
    std::cout << "the logic is right\n";
    if (argc > 1 && std::string(argv[1]) == "real") run_on_real_pins();
  } catch (const std::exception& e) {
    std::cerr << "toggle: " << e.what() << "\n";
    return 1;
  }
  return 0;
}
