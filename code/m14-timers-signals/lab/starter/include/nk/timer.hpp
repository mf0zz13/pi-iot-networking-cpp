// M14 — a timer that is a file descriptor, so an event loop can wait for it.
#pragma once
#include <sys/timerfd.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstdint>
#include <stdexcept>
#include <string>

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
    // TODO 1: fill an itimerspec with to_timespec() and hand it to set(), both below.
    //         Careful: for the kernel an initial time of zero means "disarm". Our callers mean
    //         "at once", so arm(0ms) must fire immediately.
    throw std::logic_error("TODO 1: TimerFd::arm, " + std::to_string(initial.count()) + " ms, then every " +
                           std::to_string(interval.count()) + " ms");
  }

  void disarm() { set(itimerspec{}); }

  // Readable (EPOLLIN) after the timer has fired.
  int fd() const { return fd_.get(); }

  // Call this from the handler. Returns how often the timer has fired since the last call; more
  // than 1 means that we were late. Until it is called the fd stays readable, and a
  // level-triggered loop would spin. Returns 0 if the timer has not fired.
  std::uint64_t acknowledge() {
    // TODO 2: read the 8-byte counter from the descriptor and return it.
    //         EAGAIN: the timer has not fired, return 0. EINTR: read again.
    //         Anything else: throw_errno.
    throw std::logic_error("TODO 2: TimerFd::acknowledge");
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
