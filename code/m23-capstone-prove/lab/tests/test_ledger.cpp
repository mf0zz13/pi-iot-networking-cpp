// The judge must be right before we let it judge.
#include <string>

#include <nktest.hpp>

#include "ledger.hpp"

using namespace std::chrono_literals;

TEST_CASE("TODO 8: an ordinary day has no holes") {
  Ledger ledger(10s);
  for (int i = 0; i < 100; ++i) CHECK(ledger.note(1'000'000 + i * 10'000) == Ledger::Entry::New);
  CHECK_EQ(ledger.readings(), std::size_t{100});
  CHECK_EQ(ledger.holes().size(), std::size_t{0});
}

TEST_CASE("a missing reading is a hole, a late timer is not") {
  Ledger ledger(10s);
  ledger.note(0);
  ledger.note(19'999);                      // late: the loop stood still while it connected
  CHECK_EQ(ledger.holes().size(), std::size_t{0});
  ledger.note(39'999);                      // exactly two intervals: one measurement is missing
  CHECK_EQ(ledger.holes().size(), std::size_t{1});
  CHECK_EQ(ledger.holes()[0].from_ms, 19'999);
  CHECK_EQ(ledger.holes()[0].to_ms, 39'999);
  CHECK_EQ(ledger.readings(), std::size_t{3});
}

TEST_CASE("the same reading again is allowed, also when others came in between") {
  Ledger ledger(1s);
  for (const int time : {1000, 2000, 3000}) ledger.note(time);
  for (const int time : {2000, 3000}) CHECK(ledger.note(time) == Ledger::Entry::Again);
  CHECK(ledger.note(4000) == Ledger::Entry::New);
  CHECK_EQ(ledger.readings(), std::size_t{4});
  CHECK_EQ(ledger.again(), std::size_t{2});
  CHECK_EQ(ledger.late(), std::size_t{0});
  CHECK_EQ(ledger.holes().size(), std::size_t{0});
}

TEST_CASE("an old reading that nobody has seen is Late, once, and does not count as New") {
  Ledger ledger(1s);
  ledger.note(1000);
  ledger.note(4000);                        // a hole ...
  CHECK(ledger.note(2000) == Ledger::Entry::Late);
  CHECK(ledger.note(2000) == Ledger::Entry::Again);
  CHECK(ledger.note(4500) == Ledger::Entry::New);
  CHECK_EQ(ledger.late(), std::size_t{1});
  CHECK_EQ(ledger.readings(), std::size_t{3});
  CHECK_EQ(ledger.holes().size(), std::size_t{1});   // ... stays in the book
}

TEST_CASE("the very first reading may have any time, even 0") {
  Ledger ledger(1s);
  CHECK(ledger.note(0) == Ledger::Entry::New);
  CHECK(ledger.note(0) == Ledger::Entry::Again);
  CHECK_EQ(ledger.holes().size(), std::size_t{0});
}

TEST_MAIN()
