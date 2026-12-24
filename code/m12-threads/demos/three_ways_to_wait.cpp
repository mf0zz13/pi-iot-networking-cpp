// One thread waits for news that comes after half a second. What does each way of waiting cost?
#include <sys/resource.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

// Processor time used by the calling thread so far, in milliseconds.
double cpu_ms() {
  rusage usage{};
  ::getrusage(RUSAGE_THREAD, &usage);
  const auto ms = [](const timeval& t) {
    return static_cast<double>(t.tv_sec) * 1000.0 + static_cast<double>(t.tv_usec) / 1000.0;
  };
  return ms(usage.ru_utime) + ms(usage.ru_stime);
}

// Runs `wait` here while another thread calls `tell` after 530 ms.
void measure(const std::string& name, const std::function<void()>& wait,
             const std::function<void()>& tell) {
  std::atomic<Clock::time_point> told = Clock::now();
  std::jthread messenger([&] {
    std::this_thread::sleep_for(530ms);
    told = Clock::now();
    tell();
  });
  const double before = cpu_ms();
  wait();
  const std::chrono::duration<double, std::milli> late = Clock::now() - told.load();
  std::cout << std::left << std::setw(20) << name << std::right << std::fixed
            << std::setprecision(2) << std::setw(9) << late.count() << std::setw(14)
            << cpu_ms() - before << "\n";
}

int main() {
  std::cout << "                      late ms   processor ms\n";

  std::atomic<bool> spin_flag = false;
  measure("ask all the time", [&] { while (!spin_flag) {} }, [&] { spin_flag = true; });

  std::atomic<bool> nap_flag = false;
  measure("ask every 100 ms", [&] { while (!nap_flag) std::this_thread::sleep_for(100ms); },
          [&] { nap_flag = true; });

  std::mutex mutex;
  std::condition_variable changed;
  bool news = false;   // guarded by mutex
  measure("condition variable",
          [&] {
            std::unique_lock lock(mutex);
            changed.wait(lock, [&] { return news; });
          },
          [&] {
            std::lock_guard lock(mutex);
            news = true;
            changed.notify_one();
          });
}
