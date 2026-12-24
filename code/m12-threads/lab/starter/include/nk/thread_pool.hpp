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
    // TODO 7: put `workers` threads into threads_. Each of them runs work().
    //         If starting one fails, close jobs_ so that those already running can finish, and
    //         pass the exception on.
    throw std::logic_error("TODO 7: the ThreadPool constructor");
  }

  ~ThreadPool() { shutdown(); }

  ThreadPool(const ThreadPool&) = delete;              // the workers hold a pointer to this object
  ThreadPool& operator=(const ThreadPool&) = delete;

  // Waits while the queue is full. Returns false after shutdown(): the job will not run.
  // A job must not submit to its own pool: if every worker waited for space in the queue,
  // nobody would be left to make any.
  bool submit(std::function<void()> job) {
    // TODO 4: one line: the queue already does everything the comment above promises.
    (void)job;
    throw std::logic_error("TODO 4: ThreadPool::submit");
  }

  // Finishes every job that was accepted, then stops the workers. Calling it again is harmless.
  // Call it from the thread that owns the pool, never from a job: a thread cannot wait for
  // itself to end.
  void shutdown() {
    // TODO 5: tell the workers that no more jobs will come, then wait until all have finished.
    //         (No throw here: the destructor calls this function, and a destructor must not throw.)
  }

 private:
  void work() {
    // TODO 6: take jobs out of jobs_ and run them until pop() says that there will never be
    //         another one. A job may throw anything. Report it on std::cerr as
    //         "thread pool: job failed: REASON" and carry on with the next job.
    //         (No throw here: this runs in a thread, and an escaping exception ends the program.)
  }

  // The order matters. Members are destroyed from last to first, so the threads are gone
  // before the queue that they use.
  BlockingQueue<std::function<void()>> jobs_;
  std::vector<std::jthread> threads_;
};

}  // namespace nk
