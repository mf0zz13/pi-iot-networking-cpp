// M12 — a fixed number of threads that share one queue of jobs.
#pragma once
#include <cstddef>
#include <exception>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

#include "nk/blocking_queue.hpp"

namespace nk {

// One thread per client lets clients decide how many threads your Pi has to run. With a pool,
// you decide.
class ThreadPool {
 public:
  ThreadPool(std::size_t workers, std::size_t capacity) : jobs_(capacity) {
    if (workers == 0) throw std::invalid_argument("ThreadPool: needs at least one worker");
    try {
      for (std::size_t i = 0; i < workers; ++i) {
        threads_.emplace_back([this] { work(); });
      }
    } catch (...) {
      jobs_.close();   // the system is out of threads: let those already running finish
      throw;
    }
  }

  ~ThreadPool() { shutdown(); }

  ThreadPool(const ThreadPool&) = delete;              // the workers hold a pointer to this object
  ThreadPool& operator=(const ThreadPool&) = delete;

  // Waits while the queue is full. Returns false after shutdown(): the job will not run.
  // A job must not submit to its own pool: if every worker waited for space in the queue,
  // nobody would be left to make any.
  bool submit(std::function<void()> job) { return jobs_.push(std::move(job)); }

  // Finishes every job that was accepted, then stops the workers. Calling it again is harmless.
  // Call it from the thread that owns the pool, never from a job: a thread cannot wait for
  // itself to end.
  void shutdown() {
    jobs_.close();
    threads_.clear();   // the destructor of std::jthread joins, so this waits for all of them
  }

 private:
  void work() {
    while (auto job = jobs_.pop()) {
      // An exception that leaves a thread ends the whole program. One bad job must not do that.
      try {
        (*job)();
      } catch (const std::exception& e) {
        std::cerr << "thread pool: job failed: " << e.what() << '\n';
      } catch (...) {
        std::cerr << "thread pool: job failed\n";
      }
    }
  }

  // The order matters. Members are destroyed from last to first, so the threads are gone
  // before the queue that they use.
  BlockingQueue<std::function<void()>> jobs_;
  std::vector<std::jthread> threads_;
};

}  // namespace nk
