// Shows on the breadboard what the Pi does as a router. It does not route anything: the kernel
// does. No sudo needed.
//   router_lights [INSIDE [OUTSIDE]]       default: eth0 wlan0
//   green   forwarding is on and both links are up
//   yellow  packets pass the inside interface
//   red     something is missing; the text says what
// The button prints the totals. Ctrl-C ends it.
#include <chrono>
#include <csignal>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <string>

#include "nk/bench.hpp"
#include "nk/event_loop.hpp"
#include "nk/signals.hpp"
#include "nk/timer.hpp"

using namespace std::chrono_literals;

// One number from a file of the kernel. No such file, or not readable: 0.
std::uint64_t number_in(const std::string& path) {
  std::ifstream file(path);
  std::uint64_t value = 0;
  return file >> value ? value : 0;
}

std::uint64_t packets(const std::string& interface, const std::string& direction) {
  return number_in("/sys/class/net/" + interface + "/statistics/" + direction + "_packets");
}

// "" if the Pi can route, otherwise the first thing that is missing.
std::string what_is_missing(const std::string& inside, const std::string& outside) {
  if (number_in("/proc/sys/net/ipv4/ip_forward") != 1) return "forwarding is off";
  for (const std::string& name : {inside, outside})
    if (number_in("/sys/class/net/" + name + "/carrier") != 1) return name + " has no link";
  return "";
}

int main(int argc, char** argv) {
  const std::string inside = argc > 1 ? argv[1] : "eth0";
  const std::string outside = argc > 2 ? argv[2] : "wlan0";
  try {
    nk::SignalFd signals{SIGINT, SIGTERM};
    nk::Bench bench = nk::open_bench();
    nk::EventLoop loop;
    nk::TimerFd tick;
    std::string shown = "?";   // so that the first state is always reported
    std::uint64_t seen = packets(inside, "rx") + packets(inside, "tx");

    loop.add(tick.fd(), EPOLLIN, [&](std::uint32_t) {
      tick.acknowledge();
      const std::string missing = what_is_missing(inside, outside);
      if (missing != shown) {
        std::cout << (missing.empty() ? "ready to route" : missing) << std::endl;
        shown = missing;
      }
      bench.green->set(missing.empty());
      bench.red->set(!missing.empty());

      // Only the inside interface counts. Your SSH session runs through the outside one and would
      // keep the lamp busy all the time.
      const std::uint64_t now = packets(inside, "rx") + packets(inside, "tx");
      bench.yellow->set(now != seen);
      seen = now;
    });
    loop.add(bench.button->fd(), EPOLLIN, [&](std::uint32_t) {
      while (const auto event = bench.button->read_event()) {
        if (!event->pressed) continue;
        std::cout << inside << ": " << packets(inside, "rx") << " packets in, "
                  << packets(inside, "tx") << " out" << std::endl;
      }
    });
    loop.add(signals.fd(), EPOLLIN, [&](std::uint32_t) { signals.read_signal(); loop.stop(); });
    tick.arm(0ms, 100ms);
    loop.run();
    for (const auto& lamp : {bench.red.get(), bench.yellow.get(), bench.green.get()}) lamp->set(false);
  } catch (const std::exception& problem) {
    std::cerr << "router_lights: " << problem.what() << "\n";
    return 1;
  }
}
