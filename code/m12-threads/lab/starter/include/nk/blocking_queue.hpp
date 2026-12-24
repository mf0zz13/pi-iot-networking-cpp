// M12 — a queue that threads use to hand work to each other safely.
#pragma once
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <utility>

namespace nk {

// The capacity is a design decision, not a detail. When producers are faster than consumers,
// an unlimited queue eats all the memory; this one makes the producers wait instead.
template <class T>
class BlockingQueue {
 public:
  explicit BlockingQueue(std::size_t capacity) : capacity_(capacity) {
    if (capacity == 0) throw std::invalid_argument("BlockingQueue: capacity must be at least 1");
  }

  // Waits while the queue is full. Returns false, and drops the value, once the queue is closed.
  bool push(T value) {
    // TODO 1: lock mutex_. Sleep on not_full_ until there is room or the queue is closed.
    //         Closed: return false. Otherwise add the value at the back of items_, wake up one
    //         consumer (they sleep on not_empty_) and return true.
    (void)value;
    throw std::logic_error("TODO 1: BlockingQueue::push");
  }

  // Waits while the queue is empty. After close() it still hands out what is left, so no work
  // is lost, and then returns nullopt: "there will never be anything again".
  std::optional<T> pop() {
    // TODO 2: lock mutex_. Sleep on not_empty_ until there is a value or the queue is closed.
    //         Nothing left: return std::nullopt. Otherwise move the front value out of items_,
    //         wake up one producer (they sleep on not_full_) and return the value.
    throw std::logic_error("TODO 2: BlockingQueue::pop");
  }

  // No more pushes. Everybody who is waiting must find out, so this is notify_all, not notify_one.
  void close() {
    // TODO 3: set closed_ while you hold the mutex, then wake up everybody on both condition
    //         variables.
    throw std::logic_error("TODO 3: BlockingQueue::close");
  }

  // Good for statistics only: another thread may change it before you look at the answer.
  std::size_t size() const {
    std::lock_guard lock(mutex_);
    return items_.size();
  }

 private:
  const std::size_t capacity_;
  mutable std::mutex mutex_;             // guards the two members below
  std::deque<T> items_;
  bool closed_ = false;
  std::condition_variable not_empty_;    // consumers sleep here
  std::condition_variable not_full_;     // producers sleep here
};

}  // namespace nk
