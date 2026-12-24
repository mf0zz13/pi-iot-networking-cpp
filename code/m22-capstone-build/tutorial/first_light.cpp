// Milestone 1 in one file: settings, states, lamps and a clean end. There are no other parts yet, so
// "connecting" only tries whether the broker's door is open. The functions have the same names as in
// lab/starter, so you can compare them.
//   first_light SETTINGS_FILE
#include <sys/epoll.h>

#include <chrono>
#include <csignal>
#include <cstdint>
#include <exception>
#include <string>

#include "nk/bench.hpp"
#include "nk/config.hpp"
#include "nk/connect.hpp"
#include "nk/event_loop.hpp"
#include "nk/log.hpp"
#include "nk/signals.hpp"
#include "nk/state_machine.hpp"
#include "nk/timer.hpp"

using namespace std::chrono_literals;

struct Settings {
  std::string device_id, broker;
  std::uint16_t port = 0;
  bool tls = true;
};

long in_range(const nk::Config& config, const std::string& key, long def, long low, long high) {
  const long value = config.get_int(key, def);
  if (value < low || value > high) {
    throw nk::ParseError("config: '" + key + "' must be " + std::to_string(low) + " to " +
                         std::to_string(high));
  }
  return value;
}

Settings read_settings(const nk::Config& config) {
  Settings s;
  s.device_id = config.require("device_id");
  s.broker = config.require("broker");
  s.port = static_cast<std::uint16_t>(in_range(config, "port", 8883, 1, 65535));
  s.tls = config.get_bool("tls", true);
  if (!s.tls && s.broker != "localhost" && s.broker != "127.0.0.1") {
    throw nk::ParseError("config: 'tls = false' is only for a broker on this Pi");
  }
  return s;
}

class Device {
 public:
  Device(nk::EventLoop& loop, nk::Bench& bench, std::string settings_file)
      : loop_(loop), bench_(bench), settings_file_(std::move(settings_file)) {
    loop_.add(lamp_test_.fd(), EPOLLIN, [this](std::uint32_t) {
      lamp_test_.acknowledge();
      boot();
    });
    show();                 // Booting: all three LEDs, so that a broken one is noticed
    lamp_test_.arm(1s);
  }

  void stop() { handle(nk::DeviceEvent::StopRequested); }

 private:
  void boot() {
    try {
      settings_ = read_settings(nk::Config::load(settings_file_));
    } catch (const std::exception& problem) {
      nk::log(nk::LogLevel::Error, problem.what());
      return handle(nk::DeviceEvent::BootFailed);
    }
    handle(nk::DeviceEvent::BootOk);
  }

  void handle(nk::DeviceEvent event) {
    const nk::DeviceState before = state_;
    state_ = nk::next_state(state_, event);
    if (state_ == before) return;
    nk::log(nk::LogLevel::Info, std::string(to_string(before)) + " --" + to_string(event) + "--> " +
                                    to_string(state_));
    show();
    if (state_ == nk::DeviceState::Connecting) connect();
    if (state_ == nk::DeviceState::Stopping) loop_.stop();
  }

  void show() {
    const nk::LedPattern leds = nk::leds_for(state_);
    bench_.red->set(leds.red);
    bench_.yellow->set(leds.yellow);
    bench_.green->set(leds.green);
  }

  void connect() {
    try {
      nk::tcp_connect_timeout(settings_.broker, settings_.port, 5s);   // and closed again at once
    } catch (const std::exception& problem) {
      nk::log(nk::LogLevel::Warning, problem.what());
      return handle(nk::DeviceEvent::ConnectFailed);
    }
    handle(nk::DeviceEvent::Connected);
  }

  nk::EventLoop& loop_;
  nk::Bench& bench_;
  std::string settings_file_;
  Settings settings_;
  nk::DeviceState state_ = nk::DeviceState::Booting;
  nk::TimerFd lamp_test_;
};

int main(int argc, char** argv) {
  if (argc != 2) {
    nk::log(nk::LogLevel::Error, "usage: first_light SETTINGS_FILE");
    return 2;
  }
  try {
    nk::SignalFd signals({SIGINT, SIGTERM});
    nk::Bench bench = nk::open_bench();
    nk::EventLoop loop;
    Device device(loop, bench, argv[1]);
    loop.add(signals.fd(), EPOLLIN, [&](std::uint32_t) {
      if (signals.read_signal()) device.stop();
    });
    loop.run();
    nk::log(nk::LogLevel::Info, "goodbye");
    return 0;
  } catch (const std::exception& problem) {
    nk::log(nk::LogLevel::Error, problem.what());
    return 1;
  }
}
