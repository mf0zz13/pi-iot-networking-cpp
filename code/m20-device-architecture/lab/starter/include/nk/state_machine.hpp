// M20 — What the device is doing, as ONE value with a fixed list of allowed changes. The alternative, a
// handful of bools like `connected` and `retrying`, allows combinations that make no sense.
//
//   Booting --BootOk--> Connecting --Connected--> Online
//      |                 ^      |                    |
//  BootFailed    RetryTimer   ConnectFailed    ConnectionLost
//      v                 |      v                    |
//    Fault              Backoff <--------------------+
//
//   any state --StopRequested--> Stopping (final)
#pragma once

namespace nk {

enum class DeviceState { Booting, Connecting, Online, Backoff, Fault, Stopping };
enum class DeviceEvent {
  BootOk, BootFailed, Connected, ConnectFailed, ConnectionLost, RetryTimer, StopRequested
};

// A pure function: it changes nothing and touches no hardware, so a test can try every pair.
// An event that means nothing in the current state leaves the state as it is. That is normal:
// a retry timer may still fire just after the connection came up.
inline DeviceState next_state(DeviceState state, DeviceEvent event) {
  // TODO 3: Put the drawing at the top of this file into code: StopRequested first, then a switch
  //         over the state. One arrow is missing in the drawing: ConnectionLost while Connecting
  //         leads to Backoff as well. Every other pair returns the state unchanged.
  //         Write a case for every state and no default.
  (void)event;
  return state;
}

// These switches have no `default`, so the compiler warns here if someone adds a state.
inline const char* to_string(DeviceState state) {
  switch (state) {
    case DeviceState::Booting: return "Booting";
    case DeviceState::Connecting: return "Connecting";
    case DeviceState::Online: return "Online";
    case DeviceState::Backoff: return "Backoff";
    case DeviceState::Fault: return "Fault";
    case DeviceState::Stopping: return "Stopping";
  }
  return "?";
}

inline const char* to_string(DeviceEvent event) {
  switch (event) {
    case DeviceEvent::BootOk: return "BootOk";
    case DeviceEvent::BootFailed: return "BootFailed";
    case DeviceEvent::Connected: return "Connected";
    case DeviceEvent::ConnectFailed: return "ConnectFailed";
    case DeviceEvent::ConnectionLost: return "ConnectionLost";
    case DeviceEvent::RetryTimer: return "RetryTimer";
    case DeviceEvent::StopRequested: return "StopRequested";
  }
  return "?";
}

struct LedPattern {
  bool red, yellow, green;
};

// Every state has its own pattern, so the LEDs alone tell you the state from across the room.
inline LedPattern leds_for(DeviceState state) {
  // TODO 4: The order in LedPattern is red, yellow, green.
  //           Booting     all three (a lamp test: a dead LED shows up here)
  //           Connecting  yellow            Online    green
  //           Backoff     red and yellow    Fault     red
  //           Stopping    none
  (void)state;
  return {false, false, false};
}

}  // namespace nk
