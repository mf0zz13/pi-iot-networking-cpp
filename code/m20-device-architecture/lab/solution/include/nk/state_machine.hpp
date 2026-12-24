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
  if (event == DeviceEvent::StopRequested) return DeviceState::Stopping;
  switch (state) {
    case DeviceState::Booting:
      if (event == DeviceEvent::BootOk) return DeviceState::Connecting;
      if (event == DeviceEvent::BootFailed) return DeviceState::Fault;
      break;
    case DeviceState::Connecting:
      if (event == DeviceEvent::Connected) return DeviceState::Online;
      if (event == DeviceEvent::ConnectFailed) return DeviceState::Backoff;
      if (event == DeviceEvent::ConnectionLost) return DeviceState::Backoff;  // lost mid-handshake
      break;
    case DeviceState::Online:
      if (event == DeviceEvent::ConnectionLost) return DeviceState::Backoff;
      break;
    case DeviceState::Backoff:
      if (event == DeviceEvent::RetryTimer) return DeviceState::Connecting;
      break;
    case DeviceState::Fault:  // needs a person or a restart; retrying cannot fix a bad config
    case DeviceState::Stopping:
      break;
  }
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
  switch (state) {
    case DeviceState::Booting: return {true, true, true};  // lamp test: a dead LED shows up here
    case DeviceState::Connecting: return {false, true, false};
    case DeviceState::Online: return {false, false, true};
    case DeviceState::Backoff: return {true, true, false};
    case DeviceState::Fault: return {true, false, false};
    case DeviceState::Stopping: return {false, false, false};
  }
  return {true, false, false};
}

}  // namespace nk
