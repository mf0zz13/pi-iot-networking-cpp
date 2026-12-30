// A one-function header-only library: run a job several times, at a steady pace.
#pragma once
#include <chrono>
#include <functional>
#include <thread>

namespace pace {

// Calls job(1), job(2), ... job(count) and returns how many calls it made.
// A count below 1 means no call at all. Stops early when the job returns false. If a job takes
// longer than the interval, the next calls follow without a pause until the schedule is reached
// again.
inline int repeat(int count, std::chrono::milliseconds interval,
                  const std::function<bool(int)>& job) {
  if (count < 1) return 0;
  auto due = std::chrono::steady_clock::now();
  for (int i = 1; i <= count; ++i) {
    if (!job(i)) return i;
    if (i == count) break;
    due += interval;  // from the previous due time, so the job's own time does not add up
    std::this_thread::sleep_until(due);
  }
  return count;
}

}  // namespace pace
