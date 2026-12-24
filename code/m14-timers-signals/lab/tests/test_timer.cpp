// Tests for nk/timer.hpp (TODO 1 and 2).
#include "nk/timer.hpp"

#include <sys/syscall.h>

#include "helpers.hpp"

// ---- the kernel on a bad day: this program's read() can be told to fail ------------------------
static struct BadDay {
  int interruptions = 0;   // this many calls fail with EINTR first
  int error = 0;           // not 0: every call fails with this errno value
} bad_day;

extern "C" ssize_t read(int fd, void* data, std::size_t size) {
  if (bad_day.interruptions > 0) {
    --bad_day.interruptions;
    errno = EINTR;
    return -1;
  }
  if (bad_day.error != 0) {
    errno = bad_day.error;
    return -1;
  }
  return ::syscall(SYS_read, fd, data, size);
}

// What the kernel thinks the timer is set to.
static itimerspec setting_of(const nk::TimerFd& timer) {
  itimerspec setting{};
  if (::timerfd_gettime(timer.fd(), &setting) < 0) nk::throw_errno("test: timerfd_gettime");
  return setting;
}
static std::chrono::nanoseconds to_ns(const timespec& time) {
  return std::chrono::seconds(time.tv_sec) + std::chrono::nanoseconds(time.tv_nsec);
}

TEST_CASE("TODO 1: arm(50ms) fires, and not before 50 ms have passed") {
  nk::TimerFd timer;
  const auto start = Clock::now();
  timer.arm(50ms);
  require(readable(timer.fd()), "the timer never fired");
  const auto waited = Clock::now() - start;
  require(waited >= 50ms, "the timer fired after only " + ms(waited));
}

TEST_CASE("TODO 1: arm(once) does not repeat, arm(first, interval) does") {
  nk::TimerFd timer;
  timer.arm(100s);
  require(to_ns(setting_of(timer).it_interval) == 0s, "arm(100s) set an interval. Without a second argument the timer fires once");
  timer.arm(2500ms, 1250ms);
  const auto setting = setting_of(timer);
  require(to_ns(setting.it_interval) == 1250ms,
          "arm(2500ms, 1250ms): the interval in the kernel is " + ms(to_ns(setting.it_interval)));
  require(to_ns(setting.it_value) > 1250ms && to_ns(setting.it_value) <= 2500ms,
          "arm(2500ms, 1250ms): the time to the first shot is " + ms(to_ns(setting.it_value)));
}

TEST_CASE("TODO 1: arm(0ms) means at once, not never") {
  nk::TimerFd timer;
  timer.arm(0ms);
  require(readable(timer.fd()), "arm(0ms) never fired. An it_value of zero switches a timerfd off");
}

TEST_CASE("TODO 1: arm(0ms, 1h) fires at once and keeps the interval") {
  nk::TimerFd timer;
  timer.arm(0ms, 1h);
  require(readable(timer.fd()), "arm(0ms, 1h) did not fire at once");
  require(to_ns(setting_of(timer).it_interval) == 1h, "the interval got lost");
}

TEST_CASE("TODO 1: arming again replaces the old setting, disarm() stops the timer") {
  nk::TimerFd timer;
  timer.arm(100s, 100s);
  timer.arm(200s);
  require(to_ns(setting_of(timer).it_value) > 100s, "the second arm() did not replace the first");
  timer.disarm();
  require(to_ns(setting_of(timer).it_value) == 0s, "the timer still runs after disarm()");
}

TEST_CASE("TODO 1: a negative time is refused by the kernel: system_error EINVAL") {
  nk::TimerFd timer;
  CHECK_EQ(problem_of([&] { timer.arm(-5s); }).code, EINVAL);
}

TEST_CASE("TODO 2: acknowledge returns 1 after one shot, and makes the descriptor silent") {
  nk::TimerFd timer;
  timer.arm(1ms);
  require(readable(timer.fd()), "the timer never fired");
  CHECK_EQ(timer.acknowledge(), 1u);
  require(!readable(timer.fd(), 0ms), "the descriptor is still readable after acknowledge(). An event loop would spin");
}

TEST_CASE("TODO 2: acknowledge returns 0 when the timer has not fired") {
  nk::TimerFd timer;
  CHECK_EQ(timer.acknowledge(), 0u);
  timer.arm(1h);
  CHECK_EQ(timer.acknowledge(), 0u);
}

TEST_CASE("TODO 2: acknowledge counts the ticks that were missed") {
  nk::TimerFd timer;
  timer.arm(10ms, 10ms);
  std::this_thread::sleep_for(55ms);
  const auto count = timer.acknowledge();
  require(count >= 5, "a 10 ms timer that nobody looked at for 55 ms reported " + std::to_string(count) + " ticks, expected at least 5");
}

TEST_CASE("TODO 2: interrupted by a signal (EINTR): read again") {
  nk::TimerFd timer;
  timer.arm(1ms);
  require(readable(timer.fd()), "the timer never fired");
  const Mischief today(bad_day, {.interruptions = 2});
  const auto count = timer.acknowledge();
  CHECK_EQ(count, 1u);
}

TEST_CASE("TODO 2: any other error is a system_error") {
  nk::TimerFd timer;
  const Mischief today(bad_day, {.error = EIO});
  const auto problem = problem_of([&] { timer.acknowledge(); });
  CHECK_EQ(problem.code, EIO);
}

int main() {
  const Watchdog watchdog("Does the loop in acknowledge() end for every error?");
  return nktest::run_all();
}
