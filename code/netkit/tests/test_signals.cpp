#include "nk/signals.hpp"

#include <unistd.h>

#include "nk/event_loop.hpp"
#include "nktest.hpp"
using namespace std::chrono_literals;

namespace {
bool blocked(int signal) {
  sigset_t now;
  ::pthread_sigmask(SIG_BLOCK, nullptr, &now);
  return sigismember(&now, signal) == 1;
}
}  // namespace

TEST_CASE("a signal becomes an event instead of killing the program") {
  nk::SignalFd signals({SIGTERM, SIGUSR1});
  CHECK(!signals.read_signal());
  nk::EventLoop loop;
  int got = 0;
  loop.add(signals.fd(), EPOLLIN, [&](std::uint32_t) { got = signals.read_signal().value_or(0); });
  ::kill(::getpid(), SIGTERM);
  CHECK(loop.run_once(1s));
  CHECK_EQ(got, SIGTERM);
  ::kill(::getpid(), SIGUSR1);
  CHECK(signals.read_signal() == SIGUSR1);
  CHECK(!signals.read_signal());
}

TEST_CASE("the old signal mask comes back, also when objects are nested") {
  CHECK(!blocked(SIGUSR1));
  {
    nk::SignalFd outer({SIGUSR1});
    {
      nk::SignalFd inner({SIGUSR1, SIGUSR2});
      CHECK(blocked(SIGUSR2));
    }
    CHECK(blocked(SIGUSR1));
    CHECK(!blocked(SIGUSR2));
  }
  CHECK(!blocked(SIGUSR1));
}

TEST_CASE("a signal number that does not exist is refused") {
  CHECK_THROWS(nk::SignalFd({12345}), std::system_error);
}

TEST_MAIN()
