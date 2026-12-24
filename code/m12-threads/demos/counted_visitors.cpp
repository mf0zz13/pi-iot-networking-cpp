// The same count, repaired in two ways: with a mutex and with an atomic counter.
#include <atomic>
#include <iostream>
#include <mutex>
#include <thread>
#include <vector>

constexpr int kThreads = 4;
constexpr int kVisitorsEach = 100'000;

struct Tally {
  std::mutex mutex;            // guards the two members below
  int visitors = 0;
  int even_visitors = 0;
};

int main() {
  Tally tally;
  std::atomic<int> counter = 0;
  {
    std::vector<std::jthread> doors;
    for (int i = 0; i < kThreads; ++i) {
      doors.emplace_back([&tally, &counter] {
        for (int n = 0; n < kVisitorsEach; ++n) {
          {
            std::lock_guard lock(tally.mutex);   // wait for the key, then hold it
            ++tally.visitors;
            if (tally.visitors % 2 == 0) ++tally.even_visitors;
          }                                      // the key goes back here
          ++counter;                             // one indivisible step, no mutex needed
        }
      });
    }
  }
  std::cout << "expected " << kThreads * kVisitorsEach << "\n"
            << "mutex    " << tally.visitors << ", of which even " << tally.even_visitors << "\n"
            << "atomic   " << counter << "\n";
}
