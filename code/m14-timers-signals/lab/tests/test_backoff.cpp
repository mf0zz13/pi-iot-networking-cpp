// Tests for nk/backoff.hpp (TODO 5). No clock is involved: a Backoff only calculates.
#include "nk/backoff.hpp"

#include <set>

#include "helpers.hpp"

TEST_CASE("TODO 5: the ceiling doubles up to max, the delay lies between half of it and all of it") {
  for (std::uint32_t seed = 0; seed < 200; ++seed) {
    nk::Backoff backoff(100ms, 1000ms, seed);
    int number = 0;
    for (const auto ceiling : {100ms, 200ms, 400ms, 800ms, 1000ms, 1000ms, 1000ms}) {
      const auto delay = backoff.next();
      ++number;
      require(delay >= ceiling / 2 && delay <= ceiling,
              "Backoff(100ms, 1000ms), call " + std::to_string(number) + " of next(): got " + ms(delay) +
                  ", expected " + ms(ceiling / 2) + " to " + ms(ceiling));
    }
  }
}

TEST_CASE("TODO 5: the delays use the whole range") {
  auto shortest = 1000ms, longest = 0ms;
  for (std::uint32_t seed = 0; seed < 500; ++seed) {
    const auto delay = nk::Backoff(1000ms, 60s, seed).next();
    shortest = std::min(shortest, delay);
    longest = std::max(longest, delay);
  }
  require(shortest < 600ms, "500 devices, and the shortest first delay is " + ms(shortest) + ". It should be near 500 ms");
  require(longest > 900ms, "500 devices, and the longest first delay is " + ms(longest) + ". It should be near 1000 ms");
}

TEST_CASE("TODO 5: the same seed gives the same delays, different seeds different ones") {
  std::set<std::int64_t> first_delays;
  for (std::uint32_t seed = 0; seed < 50; ++seed) {
    nk::Backoff one(10s, 60s, seed), two(10s, 60s, seed);
    const auto delay = one.next();
    require(delay == two.next(), "two objects with the same seed disagree. Draw with random_, not with a new generator");
    first_delays.insert(delay.count());
  }
  require(first_delays.size() > 40, "50 devices chose only " + std::to_string(first_delays.size()) + " different delays");
}

TEST_CASE("TODO 5: attempts() counts, reset() starts again from the first delay") {
  nk::Backoff backoff(100ms, 60s, 7);
  CHECK_EQ(backoff.attempts(), 0u);
  for (int i = 0; i < 6; ++i) backoff.next();
  CHECK_EQ(backoff.attempts(), 6u);
  backoff.reset();
  CHECK_EQ(backoff.attempts(), 0u);
  const auto delay = backoff.next();
  require(delay <= 100ms, "the first delay after reset() was " + ms(delay));
}

TEST_CASE("TODO 5: thousands of failures do not overflow") {
  nk::Backoff week(1s, 60s, 1);
  for (int i = 0; i < 10'000; ++i) {
    const auto delay = week.next();
    require(delay <= 60s && delay >= (i < 6 ? 0s : 30s), "call " + std::to_string(i + 1) + " gave " + ms(delay));
  }
  const auto huge = std::chrono::milliseconds::max();
  nk::Backoff endless(1ms, huge, 1);
  for (int i = 0; i < 100; ++i) endless.next();
  const auto delay = endless.next();
  require(delay >= huge / 2, "with the largest possible max, doubling overflowed. Compare with max_ / 2 before you double");
}

int main() {
  const Watchdog watchdog("Does the doubling stop at max_?");
  return nktest::run_all();
}
