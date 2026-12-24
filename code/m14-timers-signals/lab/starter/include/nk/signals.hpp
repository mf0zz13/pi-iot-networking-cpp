// M14 — signals as a file descriptor, so Ctrl-C is just one more event in the loop.
#pragma once
#include <sys/signalfd.h>
#include <unistd.h>

#include <cerrno>
#include <csignal>
#include <initializer_list>
#include <optional>
#include <stdexcept>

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
    // TODO 3: a) Block the wanted signals with pthread_sigmask, and let it store the old mask in
    //            previous_. It returns the error code instead of setting errno.
    //         b) Create the signalfd, non-blocking and close-on-exec, and give it to fd_.
    //         c) If b) fails, put the old mask back with restore() before you throw. A
    //            constructor that throws gets no destructor call. The exception must carry the
    //            errno of signalfd.
    throw std::logic_error("TODO 3: SignalFd constructor");
  }

  // Signals that arrived but were never read get their normal effect now.
  ~SignalFd() { restore(); }

  SignalFd(const SignalFd&) = delete;              // the old signal mask must be restored once
  SignalFd& operator=(const SignalFd&) = delete;

  // Readable (EPOLLIN) while a signal is waiting.
  int fd() const { return fd_.get(); }

  // The number of the next signal (SIGINT, SIGTERM, ...), or nullopt if none is waiting.
  std::optional<int> read_signal() {
    // TODO 4: read one signalfd_siginfo and return its ssi_signo as an int.
    //         EAGAIN: no signal is waiting, return std::nullopt. EINTR: read again.
    //         Anything else: throw_errno.
    throw std::logic_error("TODO 4: SignalFd::read_signal");
  }

 private:
  void restore() { ::pthread_sigmask(SIG_SETMASK, &previous_, nullptr); }

  sigset_t previous_{};
  UniqueFd fd_;
};

}  // namespace nk
