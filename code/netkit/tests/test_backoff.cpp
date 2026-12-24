#include "nk/backoff.hpp"

#include <set>

#include "nktest.hpp"
using namespace std::chrono_literals;

TEST_CASE("every delay lies between half the ceiling and the ceiling") {
  for (std::uint32_t seed = 0; seed < 200; ++seed) {
    nk::Backoff backoff(100ms, 1000ms, seed);
    for (const auto ceiling : {100ms, 200ms, 400ms, 800ms, 1000ms, 1000ms}) {
      const auto delay = backoff.next();
      CHECK(delay >= ceiling / 2);
      CHECK(delay <= ceiling);
    }
    CHECK_EQ(backoff.attempts(), 6u);
    backoff.reset();
    CHECK_EQ(backoff.attempts(), 0u);
    CHECK(backoff.next() <= 100ms);
  }
}

TEST_CASE("different devices choose different delays, the same seed the same ones") {
  std::set<long> delays;
  for (std::uint32_t seed = 0; seed < 50; ++seed) {
    nk::Backoff a(10s, 60s, seed), b(10s, 60s, seed);
    const auto delay = a.next();
    CHECK(delay == b.next());
    delays.insert(static_cast<long>(delay.count()));
  }
  CHECK(delays.size() > 40);
}

TEST_CASE("a device that is offline for weeks does not overflow") {
  nk::Backoff backoff(1ms, std::chrono::milliseconds::max(), 1);
  for (int i = 0; i < 100'000; ++i) CHECK(backoff.next() >= 0ms);
  CHECK(backoff.next() >= std::chrono::milliseconds::max() / 2);
}

TEST_CASE("nonsense limits are refused") {
  CHECK_THROWS(nk::Backoff(0ms, 1s), std::invalid_argument);
  CHECK_THROWS(nk::Backoff(2s, 1s), std::invalid_argument);
}

TEST_MAIN()
