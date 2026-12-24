// Tests that nk/bench.hpp, which was given to you, works with your two headers.
#include "nk/bench.hpp"

#include "nktest.hpp"

TEST_CASE("the simulated bench uses your SimulatedSensor (needs TODO 8)") {
  ::setenv("NK_SIM", "1", 1);
  nk::Bench bench = nk::open_bench();
  CHECK(bench.simulated);
  CHECK_EQ(bench.temperature->read().value, 21.0);
}

TEST_CASE("your Tmp102 can read the simulated bus (needs TODO 4, 5 and 6)") {
  ::setenv("NK_SIM", "1", 1);
  nk::Bench bench = nk::open_bench();
  CHECK_EQ(nk::Tmp102(*bench.bus).read().value, 21.0);
}

TEST_MAIN()
