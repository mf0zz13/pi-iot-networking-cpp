// Has the network set our clock yet? A Pi 4B has no battery-backed clock, so after power-on the
// answer is no for a while.
//   clock_ready [SECONDS]        waits up to that long, default 0
#include <sys/timex.h>

#include <chrono>
#include <ctime>
#include <iostream>
#include <thread>

#include "nk/error.hpp"

using namespace std::chrono_literals;

// The kernel keeps an estimate of how wrong the clock may be. It grows all the time, and the
// time service shrinks it after each successful look at a time server. 16 seconds means
// "nobody has set this clock". timedatectl uses the same rule.
bool clock_is_set() {
  timex state{};   // modes = 0: only ask, change nothing. Needs no special rights.
  if (::adjtimex(&state) < 0) nk::throw_errno("adjtimex");
  return state.maxerror < 16'000'000;   // microseconds
}

int main(int argc, char** argv) {
  try {
    const std::chrono::seconds limit(argc > 1 ? std::stoi(argv[1]) : 0);
    const auto start = std::chrono::steady_clock::now();   // not the clock that is about to jump
    while (true) {
      const bool set = clock_is_set();
      const std::time_t now = std::time(nullptr);
      std::cout << (set ? "clock is set:     " : "clock is NOT set: ") << std::ctime(&now) << std::flush;
      if (set) return 0;
      if (std::chrono::steady_clock::now() - start >= limit) return 1;
      std::this_thread::sleep_for(1s);
    }
  } catch (const std::exception& problem) {
    std::cerr << "clock_ready: " << problem.what() << "\n";
    return 2;
  }
}
