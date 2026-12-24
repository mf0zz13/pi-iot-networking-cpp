// A timer in the event loop. It compares two clocks, and it is late on purpose once.
//   ticker [SECONDS]
#include <sys/timerfd.h>
#include <unistd.h>

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <thread>

#include "nk/error.hpp"
#include "nk/event_loop.hpp"
#include "nk/unique_fd.hpp"

int main(int argc, char** argv) {
  using std::chrono::steady_clock, std::chrono::system_clock;
  const std::uint64_t seconds = argc > 1 ? std::strtoull(argv[1], nullptr, 10) : 8;

  const nk::UniqueFd timer(::timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC));
  if (!timer) nk::throw_errno("timerfd_create");

  itimerspec setting{};              // {} = all zero
  setting.it_value.tv_sec = 1;       // the first time after 1 second
  setting.it_interval.tv_sec = 1;    // then every second
  if (::timerfd_settime(timer.get(), 0, &setting, nullptr) < 0) nk::throw_errno("timerfd_settime");

  const auto wall_start = system_clock::now();
  const auto steady_start = steady_clock::now();
  std::uint64_t total = 0;

  nk::EventLoop loop;
  loop.add(timer.get(), EPOLLIN, [&](std::uint32_t) {
    std::uint64_t expirations = 0;   // how often it fired since the last read
    if (::read(timer.get(), &expirations, sizeof expirations) < 0) nk::throw_errno("read timer");
    total += expirations;

    const std::chrono::duration<double> wall = system_clock::now() - wall_start;
    const std::chrono::duration<double> steady = steady_clock::now() - steady_start;
    std::cout << std::fixed << std::setprecision(2) << "fired " << expirations << "x, total "
              << total << "   wall +" << wall.count() << " s   steady +" << steady.count()
              << " s" << std::endl;

    if (total == 3) {
      std::cout << "  ... busy for 2.5 seconds ..." << std::endl;
      std::this_thread::sleep_for(std::chrono::milliseconds(2500));  // never do this in a handler
    }
    if (total >= seconds) loop.stop();
  });
  loop.run();
}
