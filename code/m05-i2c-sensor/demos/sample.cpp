// Lesson 5 — one function that works with every sensor, and what an average can and cannot do.
#include <chrono>
#include <exception>
#include <iomanip>
#include <iostream>
#include <thread>
#include <utility>
#include <vector>

#include "nk/bench.hpp"

struct Summary {
  double lowest, highest, average;
};

// Knows nothing about I2C, files or waves. It only knows that a sensor can be read.
Summary take(nk::Sensor& sensor, int count, std::chrono::milliseconds pause) {
  double sum = 0, lowest = 0, highest = 0;
  for (int i = 0; i < count; ++i) {
    if (i > 0) std::this_thread::sleep_for(pause);
    const double value = sensor.read().value;
    if (i == 0 || value < lowest) lowest = value;
    if (i == 0 || value > highest) highest = value;
    sum += value;
  }
  return {lowest, highest, sum / count};
}

// Plays back a list. With this you decide what the "room" does.
class ScriptedSensor : public nk::Sensor {
 public:
  explicit ScriptedSensor(std::vector<double> values) : values_(std::move(values)) {}
  nk::Reading read() override {
    const double value = values_[next_];
    next_ = (next_ + 1) % values_.size();
    return {"temperature", value, "C", nk::unix_ms_now()};
  }

 private:
  std::vector<double> values_;
  std::size_t next_ = 0;
};

void report(const char* label, const Summary& s) {
  std::cout << std::left << std::setw(16) << label << std::right << std::fixed << std::setprecision(3)
            << "low " << s.lowest << "   high " << s.highest << "   average " << s.average << "\n";
}

int main() {
  using namespace std::chrono_literals;
  try {
    ScriptedSensor flicker({21.0, 21.0625, 21.0, 21.0625, 21.0625, 21.0, 21.0625, 21.0});
    ScriptedSensor one_bad({21.0, 21.0, 21.0, 21.0, 85.0, 21.0, 21.0, 21.0});
    report("last step flips", take(flicker, 8, 0ms));
    report("one wild value", take(one_bad, 8, 0ms));

    nk::Bench bench = nk::open_bench();
    const nk::Reading now = bench.temperature->read();
    std::cout << "\nthis bench: " << (bench.simulated ? "simulated" : "real") << ", metric "
              << now.metric << ", unit " << now.unit << ", unix_ms " << now.unix_ms << "\n";
    report(now.metric.c_str(), take(*bench.temperature, 8, 250ms));
  } catch (const std::exception& problem) {
    std::cerr << "error: " << problem.what() << "\n";
    return 1;
  }
}
