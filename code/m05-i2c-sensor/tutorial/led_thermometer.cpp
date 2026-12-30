// led_thermometer: the LEDs show how far the temperature has risen above a reference.
//   led_thermometer [SECONDS]      press the button to make "now" the new reference
#include <charconv>
#include <chrono>
#include <exception>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <thread>

#include "nk/bench.hpp"

using namespace std::chrono_literals;

// The chip makes a new measurement four times a second. Asking faster returns the same number.
double average(nk::Sensor& sensor, int count) {
  double sum = 0;
  for (int i = 0; i < count; ++i) {
    std::this_thread::sleep_for(250ms);
    sum += sensor.read().value;
  }
  return sum / count;
}

// 0 = near the reference, 1 = warmer, 2 = much warmer.
// Going up needs the full step. Going down needs a bit extra, so the LEDs don't flicker.
int next_level(int level, double rise) {
  constexpr double step = 0.5;
  constexpr double extra = 0.15;
  while (level < 2 && rise >= (level + 1) * step) ++level;
  while (level > 0 && rise < level * step - extra) --level;
  return level;
}

void show(nk::Bench& bench, int level) {
  bench.green->set(level == 0);
  bench.yellow->set(level == 1);
  bench.red->set(level == 2);
}

// Leaves the breadboard dark when the program ends, also after an exception.
class DarkAtTheEnd {
 public:
  explicit DarkAtTheEnd(nk::Bench& bench) : bench_(bench) {}
  ~DarkAtTheEnd() {
    try {
      show(bench_, -1);   // no LED has this level
    } catch (const std::exception&) {
      // a destructor must not throw
    }
  }
  DarkAtTheEnd(const DarkAtTheEnd&) = delete;
  DarkAtTheEnd& operator=(const DarkAtTheEnd&) = delete;

 private:
  nk::Bench& bench_;
};

bool button_was_pressed(nk::InputPin& button) {
  bool pressed = false;
  while (const auto event = button.read_event()) pressed = pressed || event->pressed;
  return pressed;
}

int parse_seconds(std::string_view text) {
  int seconds = 0;
  const char* const end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, seconds);
  if (result.ec != std::errc{} || result.ptr != end || seconds < 1) {
    throw std::invalid_argument("give the number of seconds, such as 30");
  }
  return seconds;
}

int run(int seconds) {
  nk::Bench bench = nk::open_bench();
  const DarkAtTheEnd guard(bench);

  const nk::Reading first = bench.temperature->read();
  std::cout << "watching " << first.metric << " in " << first.unit << std::endl;

  double reference = average(*bench.temperature, 4);
  std::cout << std::fixed << std::setprecision(2) << "reference " << reference << std::endl;

  int level = 0;
  for (int i = 0; i < seconds; ++i) {
    const double now = average(*bench.temperature, 4);   // takes one second
    if (button_was_pressed(*bench.button)) {
      reference = now;
      std::cout << "new reference " << reference << std::endl;
    }
    level = next_level(level, now - reference);
    show(bench, level);
    std::cout << now << "  rise " << std::showpos << now - reference << std::noshowpos << "  level "
              << level << std::endl;
  }
  return 0;
}

int main(int argc, char** argv) {
  try {
    return run(argc > 1 ? parse_seconds(argv[1]) : 30);
  } catch (const std::exception& problem) {
    std::cerr << "led_thermometer: " << problem.what() << "\n";
    return 1;
  }
}
