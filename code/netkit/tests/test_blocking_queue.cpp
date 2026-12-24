#include "nk/blocking_queue.hpp"

#include <atomic>
#include <chrono>
#include <memory>
#include <numeric>
#include <thread>
#include <vector>

#include "nktest.hpp"
using namespace std::chrono_literals;

TEST_CASE("values come out in the order they went in") {
  nk::BlockingQueue<int> queue(3);
  CHECK(queue.push(1));
  CHECK(queue.push(2));
  CHECK_EQ(queue.size(), 2u);
  CHECK(queue.pop() == 1);
  CHECK(queue.pop() == 2);
  CHECK_EQ(queue.size(), 0u);
}

TEST_CASE("move-only values are fine") {
  nk::BlockingQueue<std::unique_ptr<int>> queue(1);
  CHECK(queue.push(std::make_unique<int>(7)));
  const auto value = queue.pop();
  CHECK_EQ(**value, 7);
}

TEST_CASE("after close, pop drains the queue and then gives nullopt") {
  nk::BlockingQueue<int> queue(5);
  queue.push(1);
  queue.push(2);
  queue.close();
  CHECK(!queue.push(3));
  CHECK(queue.pop() == 1);
  CHECK(queue.pop() == 2);
  CHECK(!queue.pop());
  CHECK(!queue.pop());
}

TEST_CASE("push waits while the queue is full") {
  nk::BlockingQueue<int> queue(1);
  queue.push(1);
  std::atomic<bool> pushed = false;
  std::jthread producer([&] {
    queue.push(2);
    pushed = true;
  });
  std::this_thread::sleep_for(50ms);
  const bool too_early = pushed;
  const int first = queue.pop().value();
  const int second = queue.pop().value();
  CHECK(!too_early);
  CHECK_EQ(first, 1);
  CHECK_EQ(second, 2);
}

TEST_CASE("close wakes up everybody who is waiting") {
  nk::BlockingQueue<int> empty(1), full(1);
  full.push(0);
  std::atomic<int> woken = 0;
  {
    std::vector<std::jthread> threads;
    for (int i = 0; i < 3; ++i) {
      threads.emplace_back([&] { if (!empty.pop()) ++woken; });
      threads.emplace_back([&] { if (!full.push(1)) ++woken; });
    }
    std::this_thread::sleep_for(20ms);
    empty.close();
    full.close();
  }
  CHECK_EQ(woken.load(), 6);
}

TEST_CASE("many producers and consumers lose nothing and duplicate nothing") {
  nk::BlockingQueue<int> queue(4);
  constexpr int kProducers = 4, kEach = 2000;
  std::atomic<long> sum = 0;
  std::atomic<int> count = 0;
  std::vector<std::jthread> consumers;
  for (int i = 0; i < 3; ++i) {
    consumers.emplace_back([&] {
      while (const auto value = queue.pop()) {
        sum += *value;
        ++count;
      }
    });
  }
  {
    std::vector<std::jthread> producers;
    for (int p = 0; p < kProducers; ++p) {
      producers.emplace_back([&, p] {
        for (int i = 0; i < kEach; ++i) queue.push(p * kEach + i);
      });
    }
  }
  queue.close();
  consumers.clear();
  const long n = kProducers * kEach;
  CHECK_EQ(count.load(), n);
  CHECK_EQ(sum.load(), n * (n - 1) / 2);
}

TEST_CASE("capacity 0 is refused") { CHECK_THROWS(nk::BlockingQueue<int>(0), std::invalid_argument); }

TEST_MAIN()
