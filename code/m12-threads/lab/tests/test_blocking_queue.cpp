// TODO 1 to 3: push, pop and close.
#include <atomic>
#include <chrono>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>

#include "nk/blocking_queue.hpp"
#include "trial.hpp"

using namespace std::chrono_literals;
using Queue = nk::BlockingQueue<int>;
using Flag = std::atomic<bool>;
using Counter = std::atomic<long>;

TEST_CASE("capacity 0 is refused") { CHECK_THROWS(Queue(0), std::invalid_argument); }

TRIAL("values come out in the order they went in") {
  auto& queue = t.make<Queue>(3);
  t.step("pushing 10 and 20 into an empty queue with room for 3");
  CHECK(queue.push(10));
  CHECK(queue.push(20));
  CHECK_EQ(queue.size(), 2u);
  t.step("taking two values out of a queue that holds two");
  CHECK_EQ(queue.pop().value_or(-1), 10);
  CHECK_EQ(queue.pop().value_or(-1), 20);
  CHECK_EQ(queue.size(), 0u);
}

TRIAL("values that can only be moved are fine") {
  auto& queue = t.make<nk::BlockingQueue<std::unique_ptr<int>>>(1);
  t.step("pushing and popping one unique_ptr");
  CHECK(queue.push(std::make_unique<int>(7)));
  const auto value = queue.pop();
  CHECK(value.has_value() && *value != nullptr);
  CHECK_EQ(**value, 7);
}

TRIAL("pop waits while the queue is empty, and push wakes it up") {
  auto& queue = t.make<Queue>(1);
  auto& returned = t.make<Flag>(false);
  auto& got = t.make<std::atomic<int>>(0);
  t.thread([&] {
    got = queue.pop().value_or(-1);
    returned = true;
  });
  std::this_thread::sleep_for(100ms);
  if (returned) throw nktest::Failure{"pop() on an empty, open queue returned; it must wait"};
  t.step("waiting for a sleeping pop() to notice that push() added a value "
         "(does push notify the consumers?)");
  CHECK(queue.push(42));
  t.join();
  CHECK_EQ(got.load(), 42);
}

TRIAL("push waits while the queue is full, and pop wakes it up") {
  auto& queue = t.make<Queue>(2);
  auto& returned = t.make<Flag>(false);
  queue.push(1);
  queue.push(2);
  t.thread([&] {
    queue.push(3);
    returned = true;
  });
  std::this_thread::sleep_for(100ms);
  if (returned) throw nktest::Failure{"push() on a full queue returned; it must wait for room"};
  t.step("waiting for a sleeping push() to notice that pop() made room "
         "(does pop notify the producers?)");
  CHECK_EQ(queue.pop().value_or(-1), 1);
  t.join();
  CHECK_EQ(queue.pop().value_or(-1), 2);
  CHECK_EQ(queue.pop().value_or(-1), 3);
}

TRIAL("after close: push is refused, pop empties the queue and then gives nullopt") {
  auto& queue = t.make<Queue>(5);
  queue.push(1);
  queue.push(2);
  queue.close();
  t.step("pushing into a closed queue");
  CHECK(!queue.push(3));
  t.step("taking what is left out of a closed queue");
  CHECK_EQ(queue.pop().value_or(-1), 1);
  CHECK_EQ(queue.pop().value_or(-1), 2);
  t.step("pop() on a queue that is closed and empty (it must return nullopt, not wait)");
  CHECK(!queue.pop().has_value());
  CHECK(!queue.pop().has_value());
}

TRIAL("close wakes up everybody who is waiting") {
  auto& empty = t.make<Queue>(1);
  auto& full = t.make<Queue>(1);
  auto& refused = t.make<Counter>(0);
  full.push(0);
  for (int i = 0; i < 3; ++i) {
    t.thread([&] { if (!empty.pop()) ++refused; });
    t.thread([&] { if (!full.push(1)) ++refused; });
  }
  std::this_thread::sleep_for(100ms);
  t.step("waiting for 3 consumers and 3 producers to notice close() "
         "(does close wake up all of them, on both condition variables?)");
  empty.close();
  full.close();
  t.join();
  CHECK_EQ(refused.load(), 6);
}

TRIAL("4 producers and 3 consumers: nothing is lost, nothing comes twice") {
  constexpr long kProducers = 4, kEach = 2000, kAll = kProducers * kEach;
  auto& queue = t.make<Queue>(4);
  auto& count = t.make<Counter>(0);
  auto& sum = t.make<Counter>(0);
  auto& producing = t.make<Counter>(kProducers);
  auto& closing = t.make<Flag>(false);
  auto& woken_too_early = t.make<Flag>(false);
  auto& too_full = t.make<Flag>(false);
  t.step("moving 8000 values through a queue with room for 4 (is a wakeup missing?)");
  for (int c = 0; c < 3; ++c) {
    t.thread([&] {
      while (true) {
        const auto value = queue.pop();
        if (value) {
          ++count;
          sum += *value;
        } else if (closing) {
          return;
        } else {
          woken_too_early = true;   // nullopt from an open queue
        }
      }
    });
  }
  for (long p = 0; p < kProducers; ++p) {
    t.thread([&, p] {
      for (long i = 0; i < kEach; ++i) {
        queue.push(static_cast<int>(p * kEach + i));
        if (queue.size() > 4) too_full = true;
      }
      if (--producing == 0) {   // the last producer switches off the light
        closing = true;
        queue.close();
      }
    });
  }
  t.join();
  if (woken_too_early) {
    throw nktest::Failure{"pop() gave nullopt although the queue was still open: after a wakeup, "
                          "check again whether there really is a value"};
  }
  if (too_full) {
    throw nktest::Failure{"the queue held more values than its capacity: after a wakeup, check "
                          "again whether there really is room"};
  }
  CHECK_EQ(count.load(), kAll);
  CHECK_EQ(sum.load(), kAll * (kAll - 1) / 2);
}

TEST_MAIN()
