// Given, complete: three LEDs that show a number from 0 to 7. The class from the tutorial, except
// that it is handed its pins. So a test can hand it pins that fail.
#pragma once
#include <exception>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

#include "nk/gpio.hpp"

class Lamps {
 public:
  Lamps(std::unique_ptr<nk::OutputPin> red, std::unique_ptr<nk::OutputPin> yellow,
        std::unique_ptr<nk::OutputPin> green)
      : red_(std::move(red)), yellow_(std::move(yellow)), green_(std::move(green)) {}
  ~Lamps() {
    try {
      off();   // also when an exception ends the program early
    } catch (const std::exception&) {
      // a destructor must not throw, and off() has tried all three
    }
  }
  Lamps(const Lamps&) = delete;
  Lamps& operator=(const Lamps&) = delete;

  void show(unsigned value) {
    red_->set((value & 0b100) != 0);
    yellow_->set((value & 0b010) != 0);
    green_->set((value & 0b001) != 0);
  }

  // If one LED fails, the others still get their request. Only then is the failure reported.
  void off() {
    std::string problem;
    for (nk::OutputPin* led : {red_.get(), yellow_.get(), green_.get()}) {
      try {
        led->set(false);
      } catch (const std::exception& e) {
        problem += std::string(problem.empty() ? "" : "; ") + e.what();
      }
    }
    if (!problem.empty()) throw std::runtime_error("cannot switch off: " + problem);
  }

 private:
  std::unique_ptr<nk::OutputPin> red_, yellow_, green_;
};
