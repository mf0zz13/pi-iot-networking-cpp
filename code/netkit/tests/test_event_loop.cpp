#include "nk/event_loop.hpp"

#include <fcntl.h>
#include <sys/eventfd.h>
#include <sys/time.h>
#include <unistd.h>

#include <csignal>

#include "nktest.hpp"
using namespace std::chrono_literals;

namespace {
nk::UniqueFd ready_fd(unsigned value = 1) { return nk::UniqueFd(::eventfd(value, EFD_CLOEXEC | EFD_NONBLOCK)); }
void drain(int fd) {
  std::uint64_t value;
  CHECK_EQ(::read(fd, &value, sizeof value), ssize_t{sizeof value});
}
}  // namespace

TEST_CASE("run_once says whether something happened") {
  nk::EventLoop loop;
  CHECK(!loop.run_once(0ms));
  const auto fd = ready_fd();
  int calls = 0;
  loop.add(fd.get(), EPOLLIN, [&](std::uint32_t events) {
    CHECK(events & EPOLLIN);
    ++calls;
  });
  CHECK(loop.run_once(0ms));
  CHECK(loop.run_once(0ms));   // level-triggered: still readable, so reported again
  drain(fd.get());
  CHECK(!loop.run_once(10ms));
  CHECK_EQ(calls, 2);
}

TEST_CASE("modify changes what we wait for, remove ends it") {
  nk::EventLoop loop;
  const auto fd = ready_fd(0);
  int calls = 0;
  loop.add(fd.get(), EPOLLIN, [&](std::uint32_t) { ++calls; });
  CHECK(!loop.run_once(0ms));
  loop.modify(fd.get(), EPOLLIN | EPOLLOUT);
  CHECK(loop.run_once(0ms));
  loop.remove(fd.get());
  loop.remove(fd.get());
  CHECK(!loop.run_once(0ms));
  CHECK_EQ(calls, 1);
}

TEST_CASE("misuse is reported") {
  nk::EventLoop loop;
  const auto fd = ready_fd();
  loop.add(fd.get(), EPOLLIN, [](std::uint32_t) {});
  CHECK_THROWS(loop.add(fd.get(), EPOLLIN, [](std::uint32_t) {}), std::system_error);
  CHECK(loop.run_once(0ms));   // the first registration still works
  CHECK_THROWS(loop.modify(99, EPOLLIN), std::system_error);
  CHECK_THROWS(loop.add(-1, EPOLLIN, [](std::uint32_t) {}), std::system_error);
}

TEST_CASE("a handler may remove itself and still use its captures") {
  nk::EventLoop loop;
  const auto fd = ready_fd();
  std::string seen;
  loop.add(fd.get(), EPOLLIN, [&loop, &seen, fd = fd.get(), text = std::string(100, 'x')](std::uint32_t) {
    loop.remove(fd);
    seen = text;   // would be a use-after-free if remove() destroyed the running handler
  });
  CHECK(loop.run_once(0ms));
  CHECK_EQ(seen, std::string(100, 'x'));
  CHECK(!loop.run_once(0ms));
}

TEST_CASE("a handler may remove another one that is ready in the same turn") {
  nk::EventLoop loop;
  const auto a = ready_fd(), b = ready_fd();
  int calls = 0;
  loop.add(a.get(), EPOLLIN, [&](std::uint32_t) { ++calls; loop.remove(b.get()); });
  loop.add(b.get(), EPOLLIN, [&](std::uint32_t) { ++calls; loop.remove(a.get()); });
  CHECK(loop.run_once(0ms));
  CHECK_EQ(calls, 1);
}

TEST_CASE("a descriptor number that is reused in the same turn gets no old event") {
  nk::EventLoop loop;
  nk::UniqueFd fds[2] = {ready_fd(), ready_fd()};
  nk::UniqueFd replacement;
  int first = 0, fresh = 0;
  // Whichever handler runs first closes the other descriptor and opens a new, silent one with
  // the same number. Its handler must not see the event that belonged to the old one.
  for (int i = 0; i < 2; ++i) {
    loop.add(fds[i].get(), EPOLLIN, [&, i](std::uint32_t) {
      ++first;
      loop.remove(fds[i].get());
      nk::UniqueFd& other = fds[1 - i];
      const int number = other.get();
      loop.remove(number);
      other.reset();
      replacement = ready_fd(0);
      CHECK_EQ(replacement.get(), number);
      loop.add(number, EPOLLIN, [&](std::uint32_t) { ++fresh; });
    });
  }
  loop.run_once(0ms);
  loop.run_once(0ms);
  CHECK_EQ(first, 1);
  CHECK_EQ(fresh, 0);
  const std::uint64_t one = 1;
  CHECK_EQ(::write(replacement.get(), &one, sizeof one), ssize_t{sizeof one});
  CHECK(loop.run_once(0ms));
  CHECK_EQ(fresh, 1);
}

TEST_CASE("closing before remove is forgiven") {
  nk::EventLoop loop;
  auto fd = ready_fd();
  const int number = fd.get();
  loop.add(number, EPOLLIN, [](std::uint32_t) {});
  fd.reset();
  CHECK(!loop.run_once(0ms));
  loop.remove(number);
  fd = ready_fd();
  int calls = 0;
  loop.add(fd.get(), EPOLLIN, [&](std::uint32_t) { ++calls; });
  loop.run_once(0ms);
  CHECK_EQ(calls, 1);
}

TEST_CASE("a handler may add more, and an exception loses no events") {
  nk::EventLoop loop;
  const auto a = ready_fd(), b = ready_fd();
  int calls = 0;
  loop.add(a.get(), EPOLLIN, [&](std::uint32_t) {
    drain(a.get());
    loop.add(b.get(), EPOLLIN, [&](std::uint32_t) {
      if (++calls == 1) throw std::runtime_error("oops");
      loop.remove(b.get());
    });
  });
  CHECK(loop.run_once(0ms));
  CHECK_THROWS(loop.run_once(0ms), std::runtime_error);
  CHECK(loop.run_once(0ms));
  CHECK(!loop.run_once(0ms));
  CHECK_EQ(calls, 2);
}

TEST_CASE("stop ends run, and run works again") {
  nk::EventLoop loop;
  const auto fd = ready_fd();
  int calls = 0;
  loop.add(fd.get(), EPOLLIN, [&](std::uint32_t) {
    if (++calls % 3 == 0) loop.stop();
  });
  loop.run();
  CHECK_EQ(calls, 3);
  loop.run();
  CHECK_EQ(calls, 6);
}

TEST_CASE("a signal is not an error") {
  struct sigaction action {};
  action.sa_handler = [](int) {};
  ::sigaction(SIGALRM, &action, nullptr);
  const itimerval soon{{0, 0}, {0, 20'000}};
  ::setitimer(ITIMER_REAL, &soon, nullptr);
  nk::EventLoop loop;
  CHECK(!loop.run_once(5s));   // returns early, with "nothing happened"
}

TEST_MAIN()
