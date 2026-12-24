// GIVEN, and finished. Sentinel: a thermometer that reports across the internet, takes commands, and
// keeps its readings while nobody listens.
//   sentinel [SETTINGS_FILE]            default: /etc/sentinel/sentinel.conf
// The broker's password comes from the environment variable MQTT_PASSWORD.
//
// LEDs: all three = starting (lamp test); yellow = connecting; green = online; red and yellow =
// waiting for the next try; red = a person must look. Button: measure and announce now.
#include <sys/epoll.h>

#include <csignal>
#include <exception>
#include <string>

#include "device.hpp"
#include "nk/bench.hpp"
#include "nk/event_loop.hpp"
#include "nk/log.hpp"
#include "nk/signals.hpp"

int main(int argc, char** argv) {
  if (argc > 2) {
    nk::log(nk::LogLevel::Error, "usage: sentinel [SETTINGS_FILE]");
    return 2;
  }
  try {
    nk::SignalFd signals({SIGINT, SIGTERM, SIGUSR1});   // first, before anything could start a thread
    nk::Bench bench = nk::open_bench();
    nk::EventLoop loop;
    Device device(loop, bench, argc == 2 ? argv[1] : "/etc/sentinel/sentinel.conf");
    loop.add(signals.fd(), EPOLLIN, [&](std::uint32_t) {
      const auto signal = signals.read_signal();
      if (signal == SIGUSR1) {                          // a finger for the simulated button
        if (auto* fake = dynamic_cast<nk::FakeInput*>(bench.button.get())) {
          fake->press();
          fake->release();
        }
      } else if (signal) {
        device.stop();
      }
    });
    loop.run();
    nk::log(nk::LogLevel::Info, "goodbye");
    return 0;
  } catch (const std::exception& problem) {
    nk::log(nk::LogLevel::Error, problem.what());
    return 1;
  }
}
