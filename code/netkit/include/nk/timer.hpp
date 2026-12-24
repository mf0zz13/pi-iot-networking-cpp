// M14 — a timer that is a file descriptor, so an event loop can wait for it.
#pragma once
#include <sys/timerfd.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstdint>

#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

namespace nk {

// Uses the monotonic clock. The wall clock of a Pi jumps by days or years when NTP sets it after
// boot, and a "retry in 5 seconds" timer must not notice that.
class TimerFd {
 public:
  TimerFd() : fd_(::timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC)) {
    if (!fd_) throw_errno("timerfd_create");
  }

  // Fires once after `initial`, and then every `interval` if that is not zero. Arming a timer
  // that is already running replaces the old setting.
  void arm(std::chrono::milliseconds initial,
           std::chrono::milliseconds interval = std::chrono::milliseconds(0)) {
    itimerspec spec{};
    spec.it_value = to_timespec(initial);
    spec.it_interval = to_timespec(interval);
    // For the kernel an initial time of zero means "disarm". Our callers mean "at once".
    if (initial.count() == 0) spec.it_value.tv_nsec = 1;
    set(spec);
  }

  void disarm() { set(itimerspec{}); }

  // Readable (EPOLLIN) after the timer has fired.
  int fd() const { return fd_.get(); }

  // Call this from the handler. Returns how often the timer has fired since the last call; more
  // than 1 means that we were late. Until it is called the fd stays readable, and a
  // level-triggered loop would spin. Returns 0 if the timer has not fired.
  std::uint64_t acknowledge() {
    std::uint64_t expirations = 0;
    while (::read(fd_.get(), &expirations, sizeof expirations) < 0) {
      if (errno == EAGAIN) return 0;
      if (errno != EINTR) throw_errno("read timerfd");
    }
    return expirations;
  }

 private:
  static timespec to_timespec(std::chrono::milliseconds ms) {
    timespec ts{};
    ts.tv_sec = static_cast<time_t>(ms.count() / 1000);
    ts.tv_nsec = static_cast<long>(ms.count() % 1000 * 1'000'000);
    return ts;
  }

  void set(const itimerspec& spec) {
    if (::timerfd_settime(fd_.get(), 0, &spec, nullptr) < 0) throw_errno("timerfd_settime");
  }

  UniqueFd fd_;
};

}  // namespace nk
