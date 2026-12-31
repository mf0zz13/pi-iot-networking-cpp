// What do the fakes write down? The LED: every call. The button: only a change.
#include <iostream>

#include "nk/gpio.hpp"

int main() {
  try {
    nk::FakeOutput led("yellow", true);  // true: print the changes
    for (const bool on : {true, true, false, false}) {
      std::cout << "set(" << (on ? "true" : "false") << ")\n";
      led.set(on);
    }
    std::cout << "history: " << led.history().size() << " entries\n\n";

    nk::FakeInput button;
    button.press();
    std::cout << "press():         " << (button.read_event() ? "an event" : "nothing") << "\n";
    button.release();
    std::cout << "release():       " << (button.read_event() ? "an event" : "nothing") << "\n";
    button.release();
    std::cout << "release() again: " << (button.read_event() ? "an event" : "nothing") << "\n";
  } catch (const std::exception& e) {
    std::cerr << "fake_rules: " << e.what() << "\n";
    return 1;
  }
  return 0;
}
