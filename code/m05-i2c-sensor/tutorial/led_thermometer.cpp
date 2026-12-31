// led_thermometer: the LEDs show how far the temperature has risen above a reference.
//   led_thermometer [SECONDS]      press the button to make "now" the new reference
#include <charconv>
#include <chrono>
#include <exception>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>

#include "nk/bench.hpp"

using namespace std::chrono_literals;

// The chip makes a new measurement four times a second, so faster questions learn little.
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

// First the LEDs that must be dark, then the one that must be lit. So there are never two at once.
void show(nk::Bench& bench, int level) {
  nk::OutputPin* const leds[] = {bench.green.get(), bench.yellow.get(), bench.red.get()};
  for (int i = 0; i < 3; ++i) {
    if (i != level) leds[i]->set(false);
  }
  leds[level]->set(true);
}

// If one LED fails, the others still get their request. Only then is the failure reported.
void all_off(nk::Bench& bench) {
  std::string problem;
  for (nk::OutputPin* led : {bench.green.get(), bench.yellow.get(), bench.red.get()}) {
    try {
      led->set(false);
    } catch (const std::exception& e) {
      problem += std::string(problem.empty() ? "" : "; ") + e.what();
    }
  }
  if (!problem.empty()) throw std::runtime_error("cannot switch off: " + problem);
}

// Leaves the breadboard dark when the program ends, also after an exception.
class DarkAtTheEnd {
 public:
  explicit DarkAtTheEnd(nk::Bench& bench) : bench_(bench) {}
  ~DarkAtTheEnd() {
    try {
      all_off(bench_);
    } catch (const std::exception&) {
      // a destructor must not throw, and all_off() has tried all three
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

void check_output() {
  if (!std::cout) throw std::runtime_error("cannot write to standard output");
}

int run(int seconds) {
  nk::Bench bench = nk::open_bench();
  const DarkAtTheEnd guard(bench);

  const nk::Reading first = bench.temperature->read();
  std::cout << "watching " << first.metric << " in " << first.unit << std::endl;
  check_output();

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
    check_output();
  }
  all_off(bench);   // here a failure is reported, and the guard could not do that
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
