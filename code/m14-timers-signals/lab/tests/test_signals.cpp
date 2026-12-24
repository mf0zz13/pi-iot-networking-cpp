// Tests for nk/signals.hpp (TODO 3 and 4).
#include "nk/signals.hpp"

#include <fcntl.h>
#include <sys/syscall.h>

#include "helpers.hpp"

// ---- the kernel on a bad day: this program's read() and signalfd() can be told to fail ----------
static struct BadDay {
  int interruptions = 0;        // this many read() calls fail with EINTR first
  int read_error = 0;           // not 0: every read() fails with this errno value
  bool no_descriptors = false;  // signalfd() fails with EMFILE
} bad_day;

extern "C" ssize_t read(int fd, void* data, std::size_t size) {
  if (bad_day.interruptions > 0) {
    --bad_day.interruptions;
    errno = EINTR;
    return -1;
  }
  if (bad_day.read_error != 0) {
    errno = bad_day.read_error;
    return -1;
  }
  return ::syscall(SYS_read, fd, data, size);
}

extern "C" int signalfd(int fd, const sigset_t* mask, int flags) noexcept {
  if (bad_day.no_descriptors) {
    errno = EMFILE;
    return -1;
  }
  return static_cast<int>(::syscall(SYS_signalfd4, fd, mask, 8, flags));   // 8 bytes = 64 signals
}

static bool blocked(int signal) {
  sigset_t now;
  ::pthread_sigmask(SIG_BLOCK, nullptr, &now);
  return sigismember(&now, signal) == 1;
}

// Sends a signal to ourselves. If it is not blocked, that would end the test program, so look first.
static void send_me(int signal) {
  require(blocked(signal), "the signal is not blocked while the SignalFd exists. It would end the program");
  ::kill(::getpid(), signal);
}

TEST_CASE("TODO 3: the signals are blocked while the object lives, others are not") {
  require(!blocked(SIGUSR1), "test problem: SIGUSR1 is blocked from the start");
  {
    const nk::SignalFd signals({SIGUSR1, SIGTERM});
    require(blocked(SIGUSR1) && blocked(SIGTERM), "the constructor must block the signals (pthread_sigmask with SIG_BLOCK)");
    require(!blocked(SIGUSR2) && !blocked(SIGINT), "the constructor blocked signals that nobody asked for");
  }
  require(!blocked(SIGUSR1) && !blocked(SIGTERM), "the signals are still blocked after the SignalFd is gone. Did the constructor store the old mask in previous_?");
}

TEST_CASE("TODO 3: signals that were blocked before stay blocked: one object inside another") {
  const nk::SignalFd outer({SIGUSR1});
  {
    const nk::SignalFd inner({SIGUSR1, SIGUSR2});
    require(blocked(SIGUSR1) && blocked(SIGUSR2), "the inner object must block its signals and leave the others as they are");
  }
  require(blocked(SIGUSR1), "the inner object took away the block of the outer one");
  require(!blocked(SIGUSR2), "SIGUSR2 is still blocked");
}

TEST_CASE("TODO 3: the descriptor is non-blocking and close-on-exec") {
  const nk::SignalFd signals({SIGUSR1});
  require((::fcntl(signals.fd(), F_GETFL) & O_NONBLOCK) != 0, "SFD_NONBLOCK is missing. read_signal() would hang when no signal is waiting");
  require((::fcntl(signals.fd(), F_GETFD) & FD_CLOEXEC) != 0, "SFD_CLOEXEC is missing");
}

TEST_CASE("TODO 3: if signalfd fails, the old mask comes back and the exception says EMFILE") {
  const Mischief today(bad_day, {.no_descriptors = true});
  const auto problem = problem_of([] { const nk::SignalFd signals({SIGUSR1}); });
  const bool still_blocked = blocked(SIGUSR1);
  CHECK_EQ(problem.code, EMFILE);
  require(!still_blocked, "the constructor threw and left SIGUSR1 blocked. No destructor runs, so call restore() before you throw");
}

TEST_CASE("TODO 4: a signal becomes a number instead of ending the program") {
  nk::SignalFd signals({SIGTERM, SIGUSR1});
  send_me(SIGTERM);
  require(readable(signals.fd()), "a signal is waiting, but the descriptor is not readable");
  CHECK_EQ(signals.read_signal().value_or(0), SIGTERM);
  send_me(SIGUSR1);
  CHECK_EQ(signals.read_signal().value_or(0), SIGUSR1);
}

TEST_CASE("TODO 4: two different signals are both reported, then nothing is left") {
  nk::SignalFd signals({SIGTERM, SIGUSR1});
  send_me(SIGTERM);
  send_me(SIGUSR1);
  const int first = signals.read_signal().value_or(0), second = signals.read_signal().value_or(0);
  require((first == SIGTERM && second == SIGUSR1) || (first == SIGUSR1 && second == SIGTERM),
          "expected SIGTERM (15) and SIGUSR1 (10), got " + std::to_string(first) + " and " + std::to_string(second));
  require(!signals.read_signal().has_value(), "a third read_signal() returned something. No signal was left");
}

TEST_CASE("TODO 4: no signal waiting: nullopt, at once") {
  nk::SignalFd signals({SIGUSR1});
  require(!signals.read_signal().has_value(), "read_signal() returned a signal that nobody sent");
}

TEST_CASE("TODO 4: interrupted (EINTR): read again") {
  nk::SignalFd signals({SIGUSR1});
  send_me(SIGUSR1);
  const Mischief today(bad_day, {.interruptions = 2});
  const auto number = signals.read_signal();
  CHECK_EQ(number.value_or(0), SIGUSR1);
}

TEST_CASE("TODO 4: any other error is a system_error") {
  nk::SignalFd signals({SIGUSR1});
  const Mischief today(bad_day, {.read_error = EIO});
  const auto problem = problem_of([&] { signals.read_signal(); });
  CHECK_EQ(problem.code, EIO);
}

int main() {
  // A signal that your code never read becomes active again when its SignalFd disappears. Ignore
  // it then, or an unfinished read_signal() would end this program before it can print anything.
  // Signals that are blocked are still kept for the signalfd.
  std::signal(SIGTERM, SIG_IGN);
  std::signal(SIGUSR1, SIG_IGN);
  const Watchdog watchdog("Does read_signal() come back when no signal is waiting?");
  return nktest::run_all();
}
