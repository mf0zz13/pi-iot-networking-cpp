// Three pieces of text arrive, and each must leave later. In between, the delay gets shorter.
// Two designs: every piece has a timer of its own, or all stand in one queue with one timer.
#include <sys/epoll.h>

#include <algorithm>
#include <chrono>
#include <deque>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include "nk/event_loop.hpp"
#include "nk/timer.hpp"

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using Ms = std::chrono::milliseconds;

struct Arrival {
  std::string text;
  Ms delay;          // the setting at the moment when it arrives
};
const std::vector<Arrival> kArrivals{{"first", 300ms}, {"second", 300ms}, {"third", 50ms}};

long since(Clock::time_point start) {
  return std::chrono::duration_cast<Ms>(Clock::now() - start).count();
}

void own_timers() {
  nk::EventLoop loop;
  std::vector<std::unique_ptr<nk::TimerFd>> timers;
  const auto start = Clock::now();
  for (const Arrival& piece : kArrivals) {
    timers.push_back(std::make_unique<nk::TimerFd>());
    nk::TimerFd& timer = *timers.back();
    timer.arm(piece.delay);
    loop.add(timer.fd(), EPOLLIN, [&timer, &piece, start](std::uint32_t) {
      timer.acknowledge();
      std::cout << "  " << since(start) << " ms: " << piece.text << "\n";
    });
  }
  while (since(start) < 400) loop.run_once(50ms);
}

void one_queue() {
  struct Waiting {
    Clock::time_point leaves;
    std::string text;
  };
  nk::EventLoop loop;
  nk::TimerFd timer;
  std::deque<Waiting> queue;
  const auto start = Clock::now();
  for (const Arrival& piece : kArrivals) queue.push_back({Clock::now() + piece.delay, piece.text});

  const auto deliver = [&] {
    // Only the front may leave. If it is not due yet, the others wait behind it.
    while (!queue.empty() && queue.front().leaves <= Clock::now()) {
      std::cout << "  " << since(start) << " ms: " << queue.front().text << "\n";
      queue.pop_front();
    }
    if (queue.empty()) return loop.stop();
    const auto left = std::chrono::ceil<Ms>(queue.front().leaves - Clock::now());
    timer.arm(std::max(left, 0ms));
  };
  loop.add(timer.fd(), EPOLLIN, [&](std::uint32_t) {
    timer.acknowledge();
    deliver();
  });
  timer.arm(0ms);
  loop.run();
}

int main() {
  std::cout << "a timer for every piece:\n";
  own_timers();
  std::cout << "one queue, one timer:\n";
  one_queue();
}
