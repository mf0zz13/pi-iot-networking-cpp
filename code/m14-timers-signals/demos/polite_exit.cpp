// Blinks the green LED until somebody asks it to stop, and then leaves properly.
//   polite_exit          Ctrl-C and kill are events in the loop
//   polite_exit rude     the default: a signal ends the program on the spot
#include <sys/signalfd.h>
#include <sys/timerfd.h>
#include <unistd.h>

#include <csignal>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>

#include "nk/bench.hpp"
#include "nk/error.hpp"
#include "nk/event_loop.hpp"
#include "nk/unique_fd.hpp"

int main(int argc, char** argv) {
  const bool rude = argc > 1 && std::string(argv[1]) == "rude";

  // First thing in main: from here on the kernel keeps these two signals for us.
  sigset_t wanted;
  sigemptyset(&wanted);
  sigaddset(&wanted, SIGINT);    // Ctrl-C
  sigaddset(&wanted, SIGTERM);   // the kill command, and Linux when it shuts down
  if (!rude) {
    errno = ::pthread_sigmask(SIG_BLOCK, &wanted, nullptr);   // returns the error code
    if (errno != 0) nk::throw_errno("pthread_sigmask");
  }
  const nk::UniqueFd signals(::signalfd(-1, &wanted, SFD_NONBLOCK | SFD_CLOEXEC));
  if (!signals) nk::throw_errno("signalfd");

  const nk::Bench bench = nk::open_bench();
  nk::EventLoop loop;
  loop.add(signals.get(), EPOLLIN, [&](std::uint32_t) {
    signalfd_siginfo info{};
    if (::read(signals.get(), &info, sizeof info) < 0) nk::throw_errno("read signalfd");
    const int number = static_cast<int>(info.ssi_signo);
    std::cout << "got signal " << number << " (" << ::strsignal(number) << "), stopping"
              << std::endl;
    loop.stop();
  });

  const nk::UniqueFd timer(::timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC));
  if (!timer) nk::throw_errno("timerfd_create");
  itimerspec setting{};
  setting.it_value.tv_nsec = 1;      // the first time at once
  setting.it_interval.tv_sec = 1;    // then every second
  if (::timerfd_settime(timer.get(), 0, &setting, nullptr) < 0) nk::throw_errno("timerfd_settime");
  loop.add(timer.get(), EPOLLIN, [&](std::uint32_t) {
    std::uint64_t expirations = 0;
    if (::read(timer.get(), &expirations, sizeof expirations) < 0) nk::throw_errno("read timer");
    bench.green->set(!bench.green->get());
  });

  std::cout << "my process number is " << ::getpid() << std::endl;
  loop.run();

  // Everything below runs only if the program is allowed to finish.
  bench.green->set(false);
  std::cout << "green LED off, goodbye" << std::endl;
}
