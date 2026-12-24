// Four threads count visitors in one shared variable. The total is wrong: this is a data race.
#include <iostream>
#include <thread>
#include <vector>

constexpr int kThreads = 4;
constexpr int kVisitorsEach = 100'000;

int main() {
  int visitors = 0;
  {
    std::vector<std::jthread> doors;
    for (int i = 0; i < kThreads; ++i) {
      doors.emplace_back([&visitors] {
        for (int n = 0; n < kVisitorsEach; ++n) {
          ++visitors;
        }
      });
    }
  }   // the vector ends here, so all four threads have finished
  std::cout << "expected " << kThreads * kVisitorsEach << ", counted " << visitors << "\n";
}
