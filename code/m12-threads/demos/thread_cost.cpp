// What does a thread cost on THIS machine? Run it on the Pi: the numbers there are yours.
#include <unistd.h>

#include <chrono>
#include <condition_variable>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using Clock = std::chrono::steady_clock;

double microseconds_each(Clock::time_point start, int count) {
  const std::chrono::duration<double, std::micro> total = Clock::now() - start;
  return total.count() / count;
}

// A line such as "VmRSS:   3456 kB" from the kernel's report about this process.
long status_kib(const std::string& name) {
  std::ifstream status("/proc/self/status");
  for (std::string word; status >> word;) {
    long value = 0;
    if (word == name + ":" && status >> value) return value;
  }
  return 0;
}

int main() {
  std::cout << std::fixed << std::setprecision(2);
  std::cout << "cores: " << std::thread::hardware_concurrency() << "\n";

  // 1. Start a thread that does nothing and wait for its end.
  constexpr int kStarts = 5000;
  auto start = Clock::now();
  for (int i = 0; i < kStarts; ++i) std::jthread([] {});
  std::cout << "start and join a thread:      " << microseconds_each(start, kStarts) << " us\n";

  // 2. Lock and unlock a mutex that nobody else wants.
  constexpr int kLocks = 1'000'000;
  std::mutex mutex;
  start = Clock::now();
  for (int i = 0; i < kLocks; ++i) std::lock_guard lock(mutex);
  std::cout << "lock and unlock a free mutex: " << microseconds_each(start, kLocks) << " us\n";

  // 3. Hand the turn to a sleeping thread and get it back.
  constexpr int kRounds = 20'000;
  std::condition_variable changed;
  bool ping = false;   // guarded by mutex: true = it is the other thread's turn
  std::jthread partner([&] {
    for (int i = 0; i < kRounds; ++i) {
      std::unique_lock lock(mutex);
      changed.wait(lock, [&] { return ping; });
      ping = false;
      changed.notify_one();
    }
  });
  start = Clock::now();
  for (int i = 0; i < kRounds; ++i) {
    std::unique_lock lock(mutex);
    ping = true;
    changed.notify_one();
    changed.wait(lock, [&] { return !ping; });
  }
  std::cout << "wake a thread, get a reply:   " << microseconds_each(start, kRounds) << " us\n";

  // 4. Memory: start 200 threads that only wait, and ask the kernel before and after.
  constexpr int kIdle = 200;
  bool finished = false;   // guarded by mutex
  int waiting = 0;         // guarded by mutex
  std::vector<std::jthread> idle;
  idle.reserve(kIdle);
  const long reserved_before = status_kib("VmSize");
  const long used_before = status_kib("VmRSS");
  for (int i = 0; i < kIdle; ++i) {
    idle.emplace_back([&] {
      std::unique_lock lock(mutex);
      ++waiting;
      changed.notify_all();
      changed.wait(lock, [&] { return finished; });
    });
  }
  std::unique_lock lock(mutex);
  changed.wait(lock, [&] { return waiting == kIdle; });   // all of them really run
  std::cout << "memory per waiting thread:    " << (status_kib("VmSize") - reserved_before) / kIdle
            << " KiB reserved, " << (status_kib("VmRSS") - used_before) / kIdle << " KiB used\n";
  finished = true;
  changed.notify_all();
}
