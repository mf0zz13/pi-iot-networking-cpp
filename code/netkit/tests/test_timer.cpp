#include "nk/timer.hpp"

#include <thread>

#include "nk/event_loop.hpp"
#include "nktest.hpp"
using namespace std::chrono_literals;

TEST_CASE("fires once, and acknowledge makes the fd silent again") {
  nk::EventLoop loop;
  nk::TimerFd timer;
  std::uint64_t fired = 0;
  loop.add(timer.fd(), EPOLLIN, [&](std::uint32_t) { fired += timer.acknowledge(); });
  CHECK(!loop.run_once(0ms));
  const auto start = std::chrono::steady_clock::now();
  timer.arm(30ms);
  CHECK(loop.run_once(2s));
  CHECK(std::chrono::steady_clock::now() - start >= 30ms);
  CHECK_EQ(fired, 1u);
  CHECK(!loop.run_once(50ms));
}

TEST_CASE("an interval counts the ticks that we missed") {
  nk::TimerFd timer;
  CHECK_EQ(timer.acknowledge(), 0u);
  timer.arm(10ms, 10ms);
  std::this_thread::sleep_for(55ms);
  CHECK(timer.acknowledge() >= 5u);
  timer.disarm();
  std::this_thread::sleep_for(25ms);
  CHECK_EQ(timer.acknowledge(), 0u);
}

TEST_CASE("arm(0) means now, not never") {
  nk::EventLoop loop;
  nk::TimerFd timer;
  loop.add(timer.fd(), EPOLLIN, [&](std::uint32_t) { timer.acknowledge(); });
  timer.arm(0ms);
  CHECK(loop.run_once(1s));
}

TEST_CASE("arming again replaces the old setting") {
  nk::TimerFd timer;
  timer.arm(1ms);
  timer.arm(1h);
  std::this_thread::sleep_for(20ms);
  CHECK_EQ(timer.acknowledge(), 0u);
  CHECK_THROWS(timer.arm(-5s), std::system_error);
}

TEST_MAIN()
