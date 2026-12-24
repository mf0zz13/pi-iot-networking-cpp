// 16 jobs, done by crews of different sizes. Jobs that wait and jobs that calculate behave
// very differently.
#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <iomanip>
#include <iostream>
#include <thread>
#include <vector>

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

constexpr int kJobs = 16;

void waiting_job() { std::this_thread::sleep_for(50ms); }   // like waiting for a client

void calculating_job() {                                    // like compressing a file
  volatile std::uint32_t result = 1;   // volatile: the compiler must not skip the work
  for (int i = 0; i < 10'000'000; ++i) result = result * 1664525u + 1013904223u;
}

// Starts `size` threads. Each one takes the next job number until none is left.
double run_crew(int size, const std::function<void()>& job) {
  const auto start = Clock::now();
  std::atomic<int> next = 0;
  {
    std::vector<std::jthread> crew;
    for (int i = 0; i < size; ++i) {
      crew.emplace_back([&next, &job] {
        while (next++ < kJobs) job();   // next++ gives every job to exactly one thread
      });
    }
  }
  const std::chrono::duration<double, std::milli> took = Clock::now() - start;
  return took.count();
}

int main() {
  std::cout << "cores: " << std::thread::hardware_concurrency() << ", jobs: " << kJobs << "\n"
            << "threads   waiting ms   calculating ms\n"
            << std::fixed << std::setprecision(0);
  for (const int size : {1, 2, 4, 8, 16}) {
    std::cout << std::setw(7) << size << std::setw(13) << run_crew(size, waiting_job)
              << std::setw(17) << run_crew(size, calculating_job) << std::endl;
  }
}
