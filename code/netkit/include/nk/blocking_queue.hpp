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
    std::unique_lock lock(mutex_);
    // wait() releases the mutex while it sleeps. It can also wake up for no reason at all (a
    // "spurious wakeup"), so the condition is checked again after every wakeup.
    not_full_.wait(lock, [this] { return closed_ || items_.size() < capacity_; });
    if (closed_) return false;
    items_.push_back(std::move(value));
    lock.unlock();            // so that the thread we wake up does not have to wait for us
    not_empty_.notify_one();
    return true;
  }

  // Waits while the queue is empty. After close() it still hands out what is left, so no work
  // is lost, and then returns nullopt: "there will never be anything again".
  std::optional<T> pop() {
    std::unique_lock lock(mutex_);
    not_empty_.wait(lock, [this] { return closed_ || !items_.empty(); });
    if (items_.empty()) return std::nullopt;
    std::optional<T> value(std::move(items_.front()));
    items_.pop_front();
    lock.unlock();
    not_full_.notify_one();
    return value;
  }

  // No more pushes. Everybody who is waiting must find out, so this is notify_all, not notify_one.
  void close() {
    {
      std::lock_guard lock(mutex_);
      closed_ = true;
    }
    not_empty_.notify_all();
    not_full_.notify_all();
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
