// Reports for duty, proves four times that it is alive, and then hangs.
#include <unistd.h>

#include <chrono>
#include <thread>

#include "nk/log.hpp"
#include "nk/sd_notify.hpp"

int main() {
  using namespace std::chrono_literals;
  std::this_thread::sleep_for(1s);   // pretend: open the pins, read the sensor once
  nk::sd_notify("READY=1");

  const auto interval = nk::watchdog_interval();
  if (!interval) {
    nk::log(nk::LogLevel::Info, "nobody is watching me");
    return 0;
  }
  nk::log(nk::LogLevel::Info, "reporting every " + std::to_string(interval->count()) + " ms");
  for (int i = 0; i < 4; ++i) {
    std::this_thread::sleep_for(*interval);
    nk::sd_notify("WATCHDOG=1");
  }
  nk::log(nk::LogLevel::Warning, "now I hang");
  while (true) ::pause();   // the process exists, uses no CPU, and does nothing useful
}
