// M14 — how long to wait before the next attempt to reconnect.
#pragma once
#include <chrono>
#include <cstdint>
#include <random>
#include <stdexcept>

namespace nk {

// Every failure doubles the ceiling, up to `max`: a broken server gets room to recover. The
// delay is a random time between half the ceiling and the ceiling. Without that randomness
// ("jitter"), a thousand devices that lost the same server would all come back in the same
// second, and knock it over again.
class Backoff {
 public:
  // Pass a fixed seed in tests to get the same delays every time.
  Backoff(std::chrono::milliseconds base, std::chrono::milliseconds max,
          std::uint32_t seed = std::random_device{}())
      : base_(base), max_(max), random_(seed) {
    if (base.count() <= 0 || max < base) {
      throw std::invalid_argument("Backoff: needs 0 < base <= max");
    }
  }

  // The delay to use now. Call it once per failure.
  std::chrono::milliseconds next() {
    // TODO 5: a) ceiling = base_, doubled once for every earlier attempt, but never above max_.
    //            It must not overflow, however large attempts_ and max_ are.
    //         b) Count this attempt.
    //         c) Return a random time from ceiling / 2 to ceiling, both included, drawn with
    //            random_.
    throw std::logic_error("TODO 5: Backoff::next");
  }

  // Call it after a success, so that the next failure starts from `base` again.
  void reset() { attempts_ = 0; }

  // How many times next() was called since the start or the last reset().
  unsigned attempts() const { return attempts_; }

 private:
  std::chrono::milliseconds base_;
  std::chrono::milliseconds max_;
  std::mt19937 random_;
  unsigned attempts_ = 0;
};

}  // namespace nk
