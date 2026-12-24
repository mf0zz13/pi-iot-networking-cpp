// GIVEN. Puts the time on readings, as module 20 does: while the Pi's clock is not set yet, readings
// wait here together with their age, and get their time when the clock is right.
#pragma once
#include <unistd.h>

#include <chrono>
#include <cstddef>
#include <deque>
#include <string>
#include <utility>
#include <vector>

#include "nk/sensor.hpp"

// Modules 16 and 20 asked the kernel, with adjtimex(). Under the service of module 21 that is fatal:
// adjtimex() can also SET the clock, so ProtectClock= and the system call filter forbid it. But
// systemd-timesyncd, which sets the clock of the Pi, touches this file every time it succeeds. The
// file is in /run, which is empty after every boot.
inline bool clock_is_set() { return ::access("/run/systemd/timesync/synchronized", F_OK) == 0; }

class Stamper {
 public:
  void add(nk::Reading reading) {
    waiting_.push_back({std::move(reading), Clock::now()});
    if (waiting_.size() > kMaxWaiting) waiting_.pop_front();
  }

  // All readings that can be dated now, oldest first.
  std::vector<nk::Reading> take(bool clock_ok) {
    std::vector<nk::Reading> ready;
    if (!clock_ok) return ready;
    for (Waiting& entry : waiting_) {
      const auto age = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - entry.when);
      entry.reading.unix_ms = nk::unix_ms_now() - age.count();
      ready.push_back(std::move(entry.reading));
    }
    waiting_.clear();
    return ready;
  }

 private:
  using Clock = std::chrono::steady_clock;   // right from the first second
  static constexpr std::size_t kMaxWaiting = 1000;
  struct Waiting {
    nk::Reading reading;
    Clock::time_point when;
  };
  std::deque<Waiting> waiting_;
};
