#include "nk/bench.hpp"

#include "nktest.hpp"

TEST_CASE("NK_SIM=1 gives a complete simulated bench") {
  ::setenv("NK_SIM", "1", 1);
  nk::Bench bench = nk::open_bench();
  CHECK(bench.simulated);
  bench.red->set(true);
  bench.yellow->set(false);
  bench.green->set(true);
  CHECK(bench.red->get());
  CHECK(!bench.button->read_event());
  auto* button = dynamic_cast<nk::FakeInput*>(bench.button.get());
  CHECK(button != nullptr);
  button->press();
  CHECK(bench.button->read_event()->pressed);
  CHECK_EQ(bench.temperature->read().value, 21.0);
  CHECK_EQ(nk::Tmp102(*bench.bus).read().value, 21.0);
}

TEST_CASE("a bench can be moved while its sensor uses its bus") {
  nk::Bench bench = nk::open_bench();
  bench.temperature = std::make_unique<nk::Tmp102>(*bench.bus);
  const nk::Bench moved = std::move(bench);
  CHECK_EQ(moved.temperature->read().value, 21.0);
}

TEST_CASE("without GPIO the bench is simulated even if nobody asked") {
  if (::access("/dev/gpiochip0", F_OK) == 0) return;   // this machine has real pins: leave them alone
  ::unsetenv("NK_SIM");
  CHECK(nk::open_bench().simulated);
}

TEST_MAIN()
