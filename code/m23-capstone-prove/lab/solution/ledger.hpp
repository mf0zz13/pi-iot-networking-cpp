// The judge. Every reading that arrives anywhere is entered here, by the time of its measurement.
// The ledger answers one question: did we get everything, and in the right order?
#pragma once
#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <vector>

class Ledger {
 public:
  enum class Entry {
    New,      // the newest reading so far
    Again,    // seen before: allowed, because we promised "at least once"
    Late      // older than the newest, and never seen: the order is broken
  };
  struct Hole {
    std::int64_t from_ms, to_ms;      // the readings on both sides of the hole
  };

  // The device measures once per interval.
  explicit Ledger(std::chrono::milliseconds interval) : interval_(interval) {}

  // Enters a reading. If it is New, and two intervals or more have passed since the reading before,
  // at least one measurement is missing in between: that is a hole.
  Entry note(std::int64_t time_ms) {
    if (std::find(known_.begin(), known_.end(), time_ms) != known_.end()) {
      ++again_;
      return Entry::Again;
    }
    const bool first = known_.empty();
    if (!first && time_ms < newest_) {
      remember(time_ms);
      ++late_;
      return Entry::Late;
    }
    if (!first && time_ms - newest_ >= 2 * interval_.count()) holes_.push_back({newest_, time_ms});
    newest_ = time_ms;
    remember(time_ms);
    ++readings_;
    return Entry::New;
  }

  std::size_t readings() const { return readings_; }   // New ones
  std::size_t again() const { return again_; }
  std::size_t late() const { return late_; }
  const std::vector<Hole>& holes() const { return holes_; }

 private:
  // GIVEN. A soak lasts for days, so the memory of the judge has a limit. After a power cut, a
  // device may repeat what is still in its spool. That holds 8640 readings with our settings.
  static constexpr std::size_t kRemembered = 10'000;
  void remember(std::int64_t time_ms) {
    known_.push_back(time_ms);
    if (known_.size() > kRemembered) known_.pop_front();
  }

  std::chrono::milliseconds interval_;
  std::deque<std::int64_t> known_;
  std::int64_t newest_ = 0;
  std::size_t readings_ = 0, again_ = 0, late_ = 0;
  std::vector<Hole> holes_;
};
