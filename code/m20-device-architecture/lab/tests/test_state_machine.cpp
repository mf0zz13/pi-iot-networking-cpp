// Tests for nk/state_machine.hpp (TODO 3 and 4). No hardware, no time: a table is compared.
#include "nk/state_machine.hpp"

#include <algorithm>
#include <map>

#include "helpers.hpp"

using S = nk::DeviceState;
using E = nk::DeviceEvent;

namespace {

const std::vector<S> kStates{S::Booting, S::Connecting, S::Online, S::Backoff, S::Fault, S::Stopping};
const std::vector<E> kEvents{E::BootOk,         E::BootFailed, E::Connected,    E::ConnectFailed,
                             E::ConnectionLost, E::RetryTimer, E::StopRequested};

void step(S state, E event, S expected) {
  const S got = nk::next_state(state, event);
  require(got == expected, std::string(to_string(state)) + " + " + to_string(event) + " gave " +
                               to_string(got) + ", expected " + to_string(expected));
}

}  // namespace

TEST_CASE("TODO 3: the normal life of a device") {
  step(S::Booting, E::BootOk, S::Connecting);
  step(S::Connecting, E::ConnectFailed, S::Backoff);
  step(S::Backoff, E::RetryTimer, S::Connecting);
  step(S::Connecting, E::Connected, S::Online);
  step(S::Online, E::ConnectionLost, S::Backoff);
  step(S::Connecting, E::ConnectionLost, S::Backoff);
  step(S::Booting, E::BootFailed, S::Fault);
}

TEST_CASE("TODO 3: StopRequested works in every state, and Stopping is final") {
  for (const S state : kStates) step(state, E::StopRequested, S::Stopping);
  for (const E event : kEvents) step(S::Stopping, event, S::Stopping);
}

TEST_CASE("TODO 3: an event that means nothing here changes nothing") {
  const std::map<S, std::vector<E>> changes{
      {S::Booting, {E::BootOk, E::BootFailed}},
      {S::Connecting, {E::Connected, E::ConnectFailed, E::ConnectionLost}},
      {S::Online, {E::ConnectionLost}},
      {S::Backoff, {E::RetryTimer}},
      {S::Fault, {}},
      {S::Stopping, {}}};
  for (const auto& [state, useful] : changes) {
    for (const E event : kEvents) {
      if (event == E::StopRequested) continue;
      if (std::find(useful.begin(), useful.end(), event) == useful.end()) step(state, event, state);
    }
  }
}

TEST_CASE("TODO 4: every state has the LEDs from the table") {
  const auto lamps = [](S state) {
    const nk::LedPattern leds = nk::leds_for(state);
    std::string text;
    if (leds.red) text += " red";
    if (leds.yellow) text += " yellow";
    if (leds.green) text += " green";
    return std::string(to_string(state)) + ":" + text;
  };
  CHECK_EQ(lamps(S::Booting), "Booting: red yellow green");
  CHECK_EQ(lamps(S::Connecting), "Connecting: yellow");
  CHECK_EQ(lamps(S::Online), "Online: green");
  CHECK_EQ(lamps(S::Backoff), "Backoff: red yellow");
  CHECK_EQ(lamps(S::Fault), "Fault: red");
  CHECK_EQ(lamps(S::Stopping), "Stopping:");
}

TEST_MAIN()
