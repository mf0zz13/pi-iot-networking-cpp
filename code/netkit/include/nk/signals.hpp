// M14 — signals as a file descriptor, so Ctrl-C is just one more event in the loop.
#pragma once
#include <sys/signalfd.h>
#include <unistd.h>

#include <cerrno>
#include <csignal>
#include <initializer_list>
#include <optional>

#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

namespace nk {

// A classic signal handler can interrupt the program between any two instructions, and almost
// nothing is safe to do inside it. Here the signals are blocked instead: the kernel keeps them
// for us, and we read them when it suits us.
//
// Create it at the start of main(), BEFORE any thread. New threads inherit the blocked set; a
// thread that does not have it would receive the signal the old way, and the program would die.
class SignalFd {
 public:
  explicit SignalFd(std::initializer_list<int> signals) {
    sigset_t wanted;
    sigemptyset(&wanted);
    for (const int signal : signals) {
      if (sigaddset(&wanted, signal) < 0) throw_errno("sigaddset");
    }
    // The pthread functions return the error code instead of setting errno.
    errno = ::pthread_sigmask(SIG_BLOCK, &wanted, &previous_);
    if (errno != 0) throw_errno("pthread_sigmask");

    fd_.reset(::signalfd(-1, &wanted, SFD_NONBLOCK | SFD_CLOEXEC));
    if (!fd_) {
      const int error = errno;
      restore();   // a constructor that throws gets no destructor call, so clean up here
      errno = error;
      throw_errno("signalfd");
    }
  }

  // Signals that arrived but were never read get their normal effect now.
  ~SignalFd() { restore(); }

  SignalFd(const SignalFd&) = delete;              // the old signal mask must be restored once
  SignalFd& operator=(const SignalFd&) = delete;

  // Readable (EPOLLIN) while a signal is waiting.
  int fd() const { return fd_.get(); }

  // The number of the next signal (SIGINT, SIGTERM, ...), or nullopt if none is waiting.
  std::optional<int> read_signal() {
    signalfd_siginfo info{};
    while (::read(fd_.get(), &info, sizeof info) < 0) {
      if (errno == EAGAIN) return std::nullopt;
      if (errno != EINTR) throw_errno("read signalfd");
    }
    return static_cast<int>(info.ssi_signo);
  }

 private:
  void restore() { ::pthread_sigmask(SIG_SETMASK, &previous_, nullptr); }

  sigset_t previous_{};
  UniqueFd fd_;
};

}  // namespace nk
