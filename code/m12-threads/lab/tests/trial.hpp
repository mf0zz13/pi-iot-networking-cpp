// Runs a test that uses threads. If something waits for ever, you get a message that says
// which step got stuck, not a test program that hangs.
#pragma once
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <exception>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "nktest.hpp"

// Everything that several threads use is made with make(), because a stuck thread goes on using
// it after the test has been given up.
class Trial {
 public:
  template <class T, class... Args>
  T& make(Args&&... args) {
    auto object = std::make_shared<T>(std::forward<Args>(args)...);
    T& result = *object;
    objects_.push_back(std::move(object));
    return result;
  }

  // Starts a thread. An exception in it fails the test; it does not end the program.
  void thread(std::function<void()> body) {
    threads_.emplace_back([this, body = std::move(body)] {
      try {
        body();
      } catch (const std::exception& problem) {
        fail(problem.what());
      } catch (const nktest::Failure& failure) {
        fail(failure.message);
      }
    });
  }

  // Says what the test is waiting for from now on.
  void step(const std::string& what) {
    std::lock_guard lock(mutex_);
    step_ = what;
  }

  void join() { threads_.clear(); }

 private:
  friend void run_trial(std::function<void(Trial&)> body);

  void fail(const std::string& message) {
    std::lock_guard lock(mutex_);
    if (failure_.empty()) failure_ = message;
  }
  void run(const std::function<void(Trial&)>& body) {
    try {
      body(*this);
      join();
      while (!objects_.empty()) objects_.pop_back();   // destructors can get stuck too
    } catch (const nktest::Failure& failure) {
      fail(failure.message);
    } catch (const std::exception& problem) {
      fail(problem.what());
    }
    std::lock_guard lock(mutex_);
    finished_ = true;
    changed_.notify_all();
  }

  std::vector<std::shared_ptr<void>> objects_;
  std::vector<std::jthread> threads_;
  std::mutex mutex_;
  std::condition_variable changed_;
  std::string step_ = "starting";
  std::string failure_;
  bool finished_ = false;
};

inline void run_trial(std::function<void(Trial&)> body) {
  // If a job's exception leaves its thread, C++ ends the program. Say why before that happens.
  std::set_terminate([] {
    std::cout << "  FAIL  an exception left a thread, and that ends the whole program.\n"
                 "        Does ThreadPool::work() catch everything that a job can throw?"
              << std::endl;
    std::_Exit(1);
  });
  // Kept for ever if the test fails, because threads that are stuck still use it. Never deleted
  // on purpose: destroying a Trial waits for its threads.
  static auto& given_up = *new std::vector<std::shared_ptr<Trial>>;
  auto trial = std::make_shared<Trial>();
  std::thread([trial, body = std::move(body)] { trial->run(body); }).detach();

  std::unique_lock lock(trial->mutex_);
  trial->changed_.wait_for(lock, std::chrono::seconds(5), [&] { return trial->finished_; });
  if (trial->finished_ && trial->failure_.empty()) return;
  given_up.push_back(trial);
  if (!trial->failure_.empty()) throw nktest::Failure{trial->failure_};
  throw nktest::Failure{"stuck for 5 seconds while: " + trial->step_};
}

// A test whose body gets `Trial& t`.
#define TRIAL(name) \
  static void NKT_CAT(trial_, __LINE__)(Trial& t); \
  static nktest::Register NKT_CAT(trial_reg_, __LINE__)( \
      name, [] { run_trial(NKT_CAT(trial_, __LINE__)); }); \
  static void NKT_CAT(trial_, __LINE__)([[maybe_unused]] Trial& t)
