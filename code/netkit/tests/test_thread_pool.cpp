#include "nk/thread_pool.hpp"

#include <atomic>
#include <chrono>
#include <mutex>
#include <set>
#include <thread>

#include "nktest.hpp"
using namespace std::chrono_literals;

TEST_CASE("every accepted job runs, also those still queued at shutdown") {
  std::atomic<int> done = 0;
  nk::ThreadPool pool(3, 100);
  for (int i = 0; i < 100; ++i) {
    CHECK(pool.submit([&] {
      std::this_thread::sleep_for(100us);
      ++done;
    }));
  }
  pool.shutdown();
  CHECK_EQ(done.load(), 100);
}

TEST_CASE("submit is refused after shutdown, and a second shutdown is harmless") {
  nk::ThreadPool pool(1, 1);
  pool.shutdown();
  pool.shutdown();
  CHECK(!pool.submit([] {}));
}

TEST_CASE("the destructor finishes the work too") {
  std::atomic<int> done = 0;
  {
    nk::ThreadPool pool(2, 10);
    for (int i = 0; i < 10; ++i) pool.submit([&] { ++done; });
  }
  CHECK_EQ(done.load(), 10);
}

TEST_CASE("jobs really run in parallel") {
  // Two jobs that wait for each other can finish only if two threads run them.
  std::atomic<int> arrived = 0;
  nk::ThreadPool pool(2, 2);
  std::atomic<int> met = 0;
  for (int i = 0; i < 2; ++i) {
    pool.submit([&] {
      ++arrived;
      const auto limit = std::chrono::steady_clock::now() + 5s;
      while (arrived < 2 && std::chrono::steady_clock::now() < limit) std::this_thread::yield();
      if (arrived == 2) ++met;
    });
  }
  pool.shutdown();
  CHECK_EQ(met.load(), 2);
}

TEST_CASE("a job that throws does not take the worker with it") {
  std::ostringstream captured;
  auto* const old = std::cerr.rdbuf(captured.rdbuf());
  std::atomic<bool> second_ran = false;
  {
    nk::ThreadPool pool(1, 5);
    pool.submit([] { throw std::runtime_error("sensor on fire"); });
    pool.submit([] { throw 42; });
    pool.submit([&] { second_ran = true; });
  }
  std::cerr.rdbuf(old);
  CHECK(second_ran.load());
  CHECK(captured.str().find("sensor on fire") != std::string::npos);
}

TEST_CASE("a pool without workers is refused") {
  CHECK_THROWS(nk::ThreadPool(0, 1), std::invalid_argument);
}

TEST_MAIN()
