#include <nktest.hpp>

#include <map>
#include <set>

#include "nk/state_machine.hpp"

using namespace nk;
using S = DeviceState;
using E = DeviceEvent;

namespace {
const std::vector<S> kStates{S::Booting, S::Connecting, S::Online, S::Backoff, S::Fault, S::Stopping};
const std::vector<E> kEvents{E::BootOk, E::BootFailed, E::Connected, E::ConnectFailed, E::ConnectionLost, E::RetryTimer, E::StopRequested};
}  // namespace

TEST_CASE("every state and event pair") {
  const std::map<std::pair<S, E>, S> changes{
      {{S::Booting, E::BootOk}, S::Connecting},       {{S::Booting, E::BootFailed}, S::Fault},
      {{S::Connecting, E::Connected}, S::Online},     {{S::Connecting, E::ConnectFailed}, S::Backoff},
      {{S::Connecting, E::ConnectionLost}, S::Backoff}, {{S::Online, E::ConnectionLost}, S::Backoff},
      {{S::Backoff, E::RetryTimer}, S::Connecting}};
  for (S state : kStates) {
    for (E event : kEvents) {
      const auto found = changes.find({state, event});
      S expected = found == changes.end() ? state : found->second;
      if (event == E::StopRequested) expected = S::Stopping;
      const S actual = next_state(state, event);
      if (actual != expected)
        throw nktest::Failure{std::string(to_string(state)) + " + " + to_string(event) + " gave " + to_string(actual)};
    }
  }
}

TEST_CASE("names and LED patterns are all different") {
  std::set<std::string> names;
  std::set<int> patterns;
  for (S state : kStates) {
    names.insert(to_string(state));
    const LedPattern p = leds_for(state);
    patterns.insert(p.red * 4 + p.yellow * 2 + p.green);
  }
  CHECK_EQ(names.size(), kStates.size());
  CHECK_EQ(patterns.size(), kStates.size());
  names.clear();
  for (E event : kEvents) names.insert(to_string(event));
  CHECK_EQ(names.size(), kEvents.size());
  CHECK_EQ(std::string(to_string(S::Backoff)), "Backoff");
  CHECK(leds_for(S::Fault).red && !leds_for(S::Fault).green);
  CHECK(leds_for(S::Online).green && !leds_for(S::Online).red);
}

TEST_MAIN()
