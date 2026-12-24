// Lets people find the device: answers "who is there?" and announces the device when the button is
// pressed. The format is the discovery protocol of module 10, in discovery.hpp.
#pragma once
#include <sys/epoll.h>

#include <chrono>
#include <cstdint>
#include <random>
#include <string>
#include <system_error>

#include "discovery.hpp"
#include "nk/event_loop.hpp"
#include "nk/log.hpp"
#include "nk/tcp_server.hpp"   // local_port
#include "nk/timer.hpp"
#include "nk/udp.hpp"
#include "settings.hpp"
#include "todo.hpp"

class Beacon {
 public:
  Beacon(nk::EventLoop& loop, const Settings& settings, std::uint16_t service_port)
      : settings_(settings), service_port_(service_port),
        socket_(nk::udp_bind(settings.discovery_port, "0.0.0.0")) {
    loop.add(socket_.get(), EPOLLIN, [this](std::uint32_t) { answer(); });
    loop.add(copies_.fd(), EPOLLIN, [this](std::uint32_t) {
      copies_.acknowledge();
      send_copy();
    });
  }
  Beacon(const Beacon&) = delete;
  Beacon& operator=(const Beacon&) = delete;

  std::uint16_t port() const { return nk::local_port(socket_.get()); }

  // Joining needs a network. At boot, the program is often faster than the Wi-Fi, so a failure is
  // normal here, and the device calls join() again whenever it comes online.
  void join() {
    if (joined_) return;
    try {
      nk::join_multicast(socket_.get(), discovery_group, settings_.lan_address);
      joined_ = true;
    } catch (const std::system_error& problem) {
      nk::log(nk::LogLevel::Warning, std::string("discovery: ") + problem.what());
    }
  }

  // Nobody confirms an announcement, so it goes out three times, with the same id. Module 10 slept
  // between the copies. Here a sleep would stop the whole device, so a timer does the waiting.
  void announce() {
    join();
    // TODO 7b: keep the bytes of one Announcement with a random id in announcement_, and let copies_
    // send it three times, 60 ms apart, the first one at once.
    todo("7b: announce the device");
  }

 private:
  void answer() {
    // TODO 7a: answer the question, if it is one (answer_to). A network error is no reason to stop.
    todo("7a: answer questions");
    nk::udp_receive(socket_.get(), std::chrono::milliseconds(0));   // so that the loop does not spin
  }

  void send_copy() {
    // TODO 7b: send one copy to the group and stop the timer after the last one. If sending fails, say
    // so in the log and stop at once.
  }

  const Settings& settings_;
  std::uint16_t service_port_;
  nk::UniqueFd socket_;
  nk::TimerFd copies_;
  nk::Bytes announcement_;
  int copies_left_ = 0;
  bool joined_ = false;
};
