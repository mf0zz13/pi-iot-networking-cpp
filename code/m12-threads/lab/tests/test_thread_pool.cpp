// TODO 4 to 7: submit, shutdown, work and the constructor.
#include <atomic>
#include <chrono>
#include <functional>
#include <mutex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <thread>

#include "nk/thread_pool.hpp"
#include "trial.hpp"

using namespace std::chrono_literals;
using Pool = nk::ThreadPool;
using Flag = std::atomic<bool>;
using Counter = std::atomic<int>;

TRIAL("a pool without workers is refused") {
  CHECK_THROWS(Pool(0, 1), std::invalid_argument);
}

TRIAL("every accepted job runs, also those still in the queue at shutdown") {
  auto& done = t.make<Counter>(0);
  auto& pool = t.make<Pool>(3, 100);
  t.step("submitting 100 short jobs (the queue has room for all of them)");
  for (int i = 0; i < 100; ++i) {
    CHECK(pool.submit([&] {
      std::this_thread::sleep_for(100us);
      ++done;
    }));
  }
  t.step("shutdown() with work in the queue (does it close the queue, then wait?)");
  pool.shutdown();
  if (done != 100) {
    throw nktest::Failure{"when shutdown() returned, " + std::to_string(done) +
                          " of 100 jobs were finished; it must wait for all of them"};
  }
}

TRIAL("submit is refused after shutdown, and a second shutdown does no harm") {
  auto& pool = t.make<Pool>(2, 1);
  t.step("shutdown() while all workers sleep (does it close the queue first?)");
  pool.shutdown();
  t.step("a second shutdown()");
  pool.shutdown();
  t.step("submit() after shutdown()");
  CHECK(!pool.submit([] {}));
}

TRIAL("the pool has exactly as many threads as it was told to have") {
  auto& mutex = t.make<std::mutex>();
  auto& ids = t.make<std::set<std::thread::id>>();   // guarded by mutex
  auto& arrived = t.make<Counter>(0);
  auto& pool = t.make<Pool>(3, 20);
  t.step("running jobs on a pool with 3 workers");
  // The first three jobs wait for each other, so they need three different threads.
  for (int i = 0; i < 12; ++i) {
    pool.submit([&] {
      ++arrived;
      const auto limit = std::chrono::steady_clock::now() + 2s;
      while (arrived < 3 && std::chrono::steady_clock::now() < limit) std::this_thread::yield();
      std::lock_guard lock(mutex);
      ids.insert(std::this_thread::get_id());
    });
  }
  pool.shutdown();
  std::lock_guard lock(mutex);
  CHECK_EQ(ids.size(), 3u);
}

TRIAL("submit waits when all workers are busy and the queue is full") {
  auto& release = t.make<Flag>(false);
  auto& returned = t.make<Flag>(false);
  auto& busy = t.make<Flag>(false);
  auto& pool = t.make<Pool>(1, 1);
  t.step("waiting for the only worker to start a job");
  pool.submit([&] {
    busy = true;
    while (!release) std::this_thread::sleep_for(1ms);
  });
  while (!busy) std::this_thread::sleep_for(1ms);
  pool.submit([] {});   // fills the queue
  t.thread([&] {
    pool.submit([] {});
    returned = true;
  });
  std::this_thread::sleep_for(100ms);
  const bool too_early = returned;
  release = true;
  t.step("waiting for a sleeping submit() after the worker became free");
  t.join();
  if (too_early) throw nktest::Failure{"submit() returned although the queue was full"};
}

TRIAL("a job that throws does not take its worker with it") {
  auto& captured = t.make<std::ostringstream>();
  auto& second_ran = t.make<Flag>(false);
  auto* const old = std::cerr.rdbuf(captured.rdbuf());
  {
    Pool pool(1, 5);
    pool.submit([] { throw std::runtime_error("sensor on fire"); });
    pool.submit([] { throw 42; });
    pool.submit([&] { second_ran = true; });
    t.step("the pool's destructor, after two jobs have thrown");
  }
  std::cerr.rdbuf(old);
  CHECK(second_ran.load());
  if (captured.str().find("sensor on fire") == std::string::npos) {
    throw nktest::Failure{"the job's error message did not appear on std::cerr"};
  }
}

TEST_MAIN()
