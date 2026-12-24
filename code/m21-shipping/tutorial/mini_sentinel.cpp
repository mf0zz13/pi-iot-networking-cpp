// A small device program that behaves like a good service: it says when it is ready, proves that
// its loop still turns, logs with levels and stops when asked. The button makes it freeze.
#include <sys/epoll.h>
#include <unistd.h>

#include <chrono>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "nk/bench.hpp"
#include "nk/event_loop.hpp"
#include "nk/log.hpp"
#include "nk/sd_notify.hpp"
#include "nk/signals.hpp"
#include "nk/timer.hpp"

using namespace std::chrono_literals;
using nk::log;
using nk::LogLevel;

// The folder this program was started from: /opt/sentinel/releases/1.0.0/sentinel -> "1.0.0".
std::string version() {
  return std::filesystem::read_symlink("/proc/self/exe").parent_path().filename().string();
}

// Counts our starts in the one folder where the service may write. One small write per start.
int count_start() {
  const char* folder = std::getenv("STATE_DIRECTORY");   // set by systemd
  if (folder == nullptr) return 0;
  const std::string path = std::string(folder) + "/starts";
  int starts = 0;
  std::ifstream(path) >> starts;
  std::ofstream(path) << ++starts << "\n";
  return starts;
}

// A bug to practise on. The process stays alive, but its loop never turns again.
[[noreturn]] void freeze() {
  log(LogLevel::Warning, "freezing on purpose");
  while (true) ::pause();
}

int run() {
  nk::SignalFd signals({SIGTERM, SIGINT, SIGUSR1});
  nk::Bench bench = nk::open_bench();
  bench.red->set(false);
  bench.yellow->set(true);   // busy starting

  const auto report = [&] {
    const nk::Reading reading = bench.temperature->read();
    std::ostringstream text;
    text << reading.metric << " " << reading.value << " " << reading.unit;
    log(LogLevel::Info, text.str());
  };
  log(LogLevel::Info, "version " + version() + ", start number " + std::to_string(count_start()));
  report();   // if the sensor is dead, fail now, before we claim to be ready

  nk::EventLoop loop;
  loop.add(signals.fd(), EPOLLIN, [&](std::uint32_t) {
    const auto signal = signals.read_signal();
    if (signal == SIGUSR1) freeze();   // for a bench without a button
    if (signal) loop.stop();
  });
  loop.add(bench.button->fd(), EPOLLIN, [&](std::uint32_t) {
    const auto event = bench.button->read_event();
    if (event && event->pressed) freeze();
  });

  nk::TimerFd blink, sample, watchdog;
  bool lit = false;
  loop.add(blink.fd(), EPOLLIN, [&](std::uint32_t) {
    blink.acknowledge();
    lit = !lit;
    if (!bench.simulated) bench.green->set(lit);   // a simulated LED would fill the log
  });
  blink.arm(500ms, 500ms);
  loop.add(sample.fd(), EPOLLIN, [&](std::uint32_t) {
    sample.acknowledge();
    report();
  });
  sample.arm(60s, 60s);

  // The proof of life comes from the loop that does the work, not from a thread of its own.
  if (const auto interval = nk::watchdog_interval()) {
    loop.add(watchdog.fd(), EPOLLIN, [&](std::uint32_t) {
      watchdog.acknowledge();
      nk::sd_notify("WATCHDOG=1");
    });
    watchdog.arm(*interval, *interval);
    log(LogLevel::Info, "watchdog: reporting every " + std::to_string(interval->count()) + " ms");
  }

  bench.yellow->set(false);
  nk::sd_notify("READY=1");
  loop.run();

  nk::sd_notify("STOPPING=1");
  log(LogLevel::Info, "stopping");
  bench.green->set(false);
  return 0;
}

int main() {
  try {
    return run();
  } catch (const std::exception& problem) {
    log(LogLevel::Error, problem.what());
    return 1;
  }
}
