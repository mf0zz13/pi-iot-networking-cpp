// Hold the button for three seconds to ask for a factory reset. A short press must do nothing.
// The program is one value, State, and one table of allowed changes.
//   hold_to_reset          Ctrl-C ends it. With NK_SIM=1, Enter presses, Enter again lets go.
#include <poll.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <iostream>
#include <thread>

#include "nk/bench.hpp"

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

enum class State { Idle, Holding, Armed, Done };
enum class Event { Press, Release, HoldTimer };

// Changes nothing and touches no hardware. An event that means nothing here leaves the state alone.
State next(State state, Event event) {
  switch (state) {
    case State::Idle:
      if (event == Event::Press) return State::Holding;
      break;
    case State::Holding:
      if (event == Event::Release) return State::Idle;
      if (event == Event::HoldTimer) return State::Armed;
      break;
    case State::Armed:
      if (event == Event::Release) return State::Done;
      break;
    case State::Done:
      break;   // final
  }
  return state;
}

const char* name(State state) {
  switch (state) {
    case State::Idle: return "Idle";
    case State::Holding: return "Holding";
    case State::Armed: return "Armed";
    case State::Done: return "Done";
  }
  return "?";
}

int main() {
  try {
    nk::Bench bench = nk::open_bench();
    State state = State::Idle;
    Clock::time_point deadline{};   // only meaningful in Holding

    // The one place where the state changes, and where entering a state has its effects.
    const auto handle = [&](Event event) {
      const State before = state;
      state = next(state, event);
      if (state == before) return;
      std::cout << name(before) << " -> " << name(state) << std::endl;
      if (state == State::Holding) deadline = Clock::now() + 3s;
      bench.yellow->set(state == State::Holding);
      bench.red->set(state == State::Armed);
      bench.green->set(state == State::Done);
    };

    bool held = false;   // simulation only
    while (state != State::Done) {
      int wait_ms = -1;
      if (state == State::Holding) {
        const auto left = std::chrono::ceil<std::chrono::milliseconds>(deadline - Clock::now());
        wait_ms = static_cast<int>(std::max<std::chrono::milliseconds::rep>(left.count(), 0));
      }
      pollfd sources[] = {{bench.button->fd(), POLLIN, 0}, {bench.simulated ? 0 : -1, POLLIN, 0}};
      if (::poll(sources, 2, wait_ms) == 0) handle(Event::HoldTimer);
      if (sources[1].revents != 0) {   // Enter: change between pressed and released
        char text[64];
        if (::read(0, text, sizeof text) <= 0) return 0;
        auto& fake = static_cast<nk::FakeInput&>(*bench.button);
        held = !held;
        held ? fake.press() : fake.release();
      }
      while (const auto edge = bench.button->read_event()) {
        handle(edge->pressed ? Event::Press : Event::Release);
      }
    }
    std::cout << "a real device would now delete its settings and restart" << std::endl;
    std::this_thread::sleep_for(2s);
  } catch (const std::exception& problem) {
    std::cerr << "hold_to_reset: " << problem.what() << "\n";
    return 1;
  }
}
