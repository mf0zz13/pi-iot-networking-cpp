// What an average can do, and what it cannot.
#include <chrono>
#include <exception>
#include <iomanip>
#include <iostream>
#include <thread>
#include <utility>
#include <vector>

#include "nk/bench.hpp"

using namespace std::chrono_literals;

struct Summary {
  double lowest, highest, average;
};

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

// Goes through a list, and takes the next value every 250 ms, like a chip that measures four
// times a second. You decide what the "room" does.
class ScriptedSensor : public nk::Sensor {
 public:
  explicit ScriptedSensor(std::vector<double> values) : values_(std::move(values)) {}
  nk::Reading read() override {
    const auto measurement = static_cast<std::size_t>((std::chrono::steady_clock::now() - start_) / 250ms);
    return {"temperature", values_.at(measurement % values_.size()), "C", nk::unix_ms_now()};
  }

 private:
  std::vector<double> values_;
  std::chrono::steady_clock::time_point start_ = std::chrono::steady_clock::now();
};

void report(const char* label, const Summary& s) {
  std::cout << std::left << std::setw(27) << label << std::right << std::fixed << std::setprecision(3)
            << "low " << s.lowest << "   high " << s.highest << "   average " << s.average << std::endl;
}

int main() {
  try {
    ScriptedSensor flicker({21.0, 21.0625, 21.0, 21.0625, 21.0625, 21.0, 21.0625, 21.0});
    report("flickers, 8 at once", take(flicker, 8, 0ms));
    ScriptedSensor again({21.0, 21.0625, 21.0, 21.0625, 21.0625, 21.0, 21.0625, 21.0});
    report("flickers, 8 in 2 seconds", take(again, 8, 250ms));
    ScriptedSensor one_bad({21.0, 21.0, 21.0, 21.0, 85.0, 21.0, 21.0, 21.0});
    report("one wild value, 8 in 2 s", take(one_bad, 8, 250ms));

    nk::Bench bench = nk::open_bench();
    std::cout << "\n" << (bench.simulated ? "a pretend" : "a real") << " bench, "
              << bench.temperature->read().metric << std::endl;
    report("8 in 2 seconds", take(*bench.temperature, 8, 250ms));
  } catch (const std::exception& problem) {
    std::cerr << "sample: " << problem.what() << "\n";
    return 1;
  }
}
