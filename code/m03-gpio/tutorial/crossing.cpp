// A traffic light with a button for pedestrians.
//   crossing          run on the breadboard (NK_SIM=1: with pretend parts)
//   crossing test     check the logic with fakes
#include <poll.h>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <thread>

#include "nk/gpio.hpp"

using namespace std::chrono_literals;
using std::chrono::milliseconds;
using std::chrono::steady_clock;

struct Lights {
  std::unique_ptr<nk::OutputPin> red, yellow, green;
};

struct Times {
  milliseconds min_green, more_green, yellow, red;
};

bool simulated() {
  const char* value = std::getenv("NK_SIM");
  return value != nullptr && std::string_view(value) == "1";
}

std::unique_ptr<nk::OutputPin> open_led(unsigned line, const std::string& name) {
  if (simulated()) return std::make_unique<nk::FakeOutput>(name, true);
  return std::make_unique<nk::GpioOutput>(line);
}

// Never more than one LED at a time: everything off first, then the one we want.
void show(Lights& lights, nk::OutputPin& wanted) {
  for (nk::OutputPin* led : {lights.red.get(), lights.yellow.get(), lights.green.get()}) {
    if (led != &wanted) led->set(false);
  }
  wanted.set(true);
}

// Waits until the button goes down, or until `limit` has passed.
bool wait_for_press(nk::InputPin& button, milliseconds limit) {
  const auto deadline = steady_clock::now() + limit;
  for (;;) {
    while (const auto event = button.read_event()) {
      if (event->pressed) return true;
    }
    const auto left = std::chrono::ceil<milliseconds>(deadline - steady_clock::now());
    if (left <= 0ms) return false;
    pollfd waiter{button.fd(), POLLIN, 0};
    if (poll(&waiter, 1, static_cast<int>(left.count())) < 0 && errno != EINTR) nk::throw_errno("poll");
  }
}

void forget_old_presses(nk::InputPin& button) {
  while (button.read_event()) {
  }
}

// One round: green, yellow, red. Returns true if a pedestrian cut the green short.
bool one_round(Lights& lights, nk::InputPin& button, const Times& times) {
  lights.red->set(false);      // here the last red ends,
  forget_old_presses(button);  // and every press up to now belongs to it
  show(lights, *lights.green);
  std::this_thread::sleep_for(times.min_green);
  const bool asked = wait_for_press(button, times.more_green);
  show(lights, *lights.yellow);
  std::this_thread::sleep_for(times.yellow);
  show(lights, *lights.red);
  std::this_thread::sleep_for(times.red);
  return asked;
}

// A fake with a plan: somebody presses the button while this LED is lit, right after it goes on
// or right before it goes off.
class PresserLed : public nk::FakeOutput {
 public:
  PresserLed(nk::FakeInput& button, const std::string& name = "", bool verbose = false)
      : nk::FakeOutput(name, verbose), button_(button) {}

  bool after_on = false;
  bool before_off = false;

  void set(bool on) override {
    const bool goes_on = on && !get();
    const bool goes_off = !on && get();
    if (goes_off && before_off) tap();
    nk::FakeOutput::set(on);
    if (goes_on && after_on) tap();
  }

 private:
  void tap() {
    button_.press();
    button_.release();
  }
  nk::FakeInput& button_;
};

bool expect(bool ok, const std::string& what) {
  std::cout << (ok ? "  ok    " : "  FAIL  ") << what << "\n";
  return ok;
}

struct Result {
  bool asked;
  milliseconds took;
};

Result timed_round(Lights& lights, nk::InputPin& button, const Times& times) {
  const auto start = steady_clock::now();
  const bool asked = one_round(lights, button, times);
  return {asked, std::chrono::floor<milliseconds>(steady_clock::now() - start)};
}

bool test_logic() {
  const Times quick{5ms, 40ms, 5ms, 5ms};  // 55 ms without a press, 15 ms with an early one
  bool ok = true;
  {
    nk::FakeInput button;
    Lights lights{std::make_unique<nk::FakeOutput>(), std::make_unique<nk::FakeOutput>(),
                  std::make_unique<nk::FakeOutput>()};
    const Result round = timed_round(lights, button, quick);
    ok &= expect(!round.asked && round.took >= 55ms, "nobody presses: the round takes its full time");
    ok &= expect(lights.red->get() && !lights.yellow->get() && !lights.green->get(),
                 "a round ends with red alone");
  }
  {
    nk::FakeInput button;
    auto green = std::make_unique<PresserLed>(button);
    green->after_on = true;
    Lights lights{std::make_unique<nk::FakeOutput>(), std::make_unique<nk::FakeOutput>(), std::move(green)};
    const Result round = timed_round(lights, button, quick);
    ok &= expect(round.asked, "a press during green cuts it short");
    ok &= expect(round.took >= 15ms, "but the first part of green runs in full");
  }
  for (const bool late : {false, true}) {
    nk::FakeInput button;
    auto red = std::make_unique<PresserLed>(button);
    red->after_on = !late;
    red->before_off = late;
    Lights lights{std::move(red), std::make_unique<nk::FakeOutput>(), std::make_unique<nk::FakeOutput>()};
    one_round(lights, button, quick);
    const Result next = timed_round(lights, button, quick);
    ok &= expect(!next.asked && next.took >= 55ms, late ? "nor does one at the last moment of red"
                                                        : "a press during red does not cut the next green");
  }
  return ok;
}

void run() {
  Lights lights{open_led(17, "red"), open_led(27, "yellow"), open_led(22, "green")};
  std::unique_ptr<nk::InputPin> button;
  PresserLed* pretend = nullptr;  // only in simulation: the green LED that can press the button
  if (simulated()) {
    auto fake_button = std::make_unique<nk::FakeInput>();
    auto fake_green = std::make_unique<PresserLed>(*fake_button, "green", true);
    pretend = fake_green.get();
    lights.green = std::move(fake_green);
    button = std::move(fake_button);
  } else {
    button = std::make_unique<nk::GpioInput>(23);
  }

  const Times times{3s, 5s, 1s, 3s};
  for (int round = 1; round <= 4; ++round) {
    if (pretend != nullptr) pretend->after_on = (round == 2);
    const auto start = steady_clock::now();
    const bool asked = one_round(lights, *button, times);
    const auto took = std::chrono::round<std::chrono::seconds>(steady_clock::now() - start);
    std::cout << "round " << round << ": " << took.count() << " s"
              << (asked ? ", a pedestrian pressed" : "") << std::endl;
  }
  lights.red->set(false);
}

int main(int argc, char** argv) {
  try {
    if (argc > 1 && std::string_view(argv[1]) == "test") return test_logic() ? 0 : 1;
    run();
  } catch (const std::exception& e) {
    std::cerr << "crossing: " << e.what() << "\n";
    return 1;
  }
  return 0;
}
