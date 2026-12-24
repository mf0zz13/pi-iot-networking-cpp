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
#include "nk/ipv4.hpp"
#include "nk/log.hpp"
#include "nk/tcp_server.hpp"   // local_port
#include "nk/timer.hpp"
#include "nk/udp.hpp"
#include "settings.hpp"

class Beacon {
 public:
  Beacon(nk::EventLoop& loop, const Settings& settings, std::uint16_t service_port)
      : settings_(settings), service_port_(service_port),
        socket_(nk::udp_bind(settings.discovery_port, "0.0.0.0")) {
    if (!nk::Ipv4Addr::parse(settings.lan_address)) {
      throw nk::ParseError("config: 'lan_address' must be an IPv4 address of this Pi");
    }
    loop.add(socket_.get(), EPOLLIN, [this](std::uint32_t) { answer(); });
    loop.add(copies_.fd(), EPOLLIN, [this](std::uint32_t) {
      copies_.acknowledge();
      send_copy();
    });
    loop.add(join_again_.fd(), EPOLLIN, [this](std::uint32_t) {
      join_again_.acknowledge();
      join();
    });
    join_again_.arm(std::chrono::milliseconds(0), std::chrono::seconds(10));
  }
  Beacon(const Beacon&) = delete;
  Beacon& operator=(const Beacon&) = delete;

  std::uint16_t port() const { return nk::local_port(socket_.get()); }

  // Joining needs a network. At boot, the program is often faster than the Wi-Fi, so a failure is
  // normal here: one line in the log, and join_again_ tries every 10 seconds until it works. This
  // must not wait for the broker. A device that cannot reach its broker is the one that people look for.
  void join() {
    if (joined_) return;
    try {
      nk::join_multicast(socket_.get(), discovery_group, settings_.lan_address);
      joined_ = true;
      join_again_.disarm();
    } catch (const std::system_error& problem) {
      if (!complained_) nk::log(nk::LogLevel::Warning, std::string("discovery: ") + problem.what());
      complained_ = true;
    }
  }

  // Nobody confirms an announcement, so it goes out three times, with the same id. Module 10 slept
  // between the copies. Here a sleep would stop the whole device, so a timer does the waiting.
  void announce() {
    join();
    announcement_ = encode_discovery({DiscoveryKind::Announcement, std::random_device{}(),
                                      service_port_, settings_.device_id});
    copies_left_ = 3;
    copies_.arm(std::chrono::milliseconds(0), std::chrono::milliseconds(60));
  }

 private:
  void answer() {
    try {
      const auto question = nk::udp_receive(socket_.get(), std::chrono::milliseconds(0));
      if (!question) return;
      if (const auto reply = answer_to(question->data, settings_.device_id, service_port_)) {
        nk::udp_send(socket_.get(), question->from, *reply);
      }
    } catch (const std::system_error&) {
      // The network went away between the question and the answer. The finder will ask again.
    }
  }

  void send_copy() {
    try {
      nk::udp_send(socket_.get(), nk::resolve(discovery_group, announcement_port, SOCK_DGRAM).front(),
                   announcement_);
    } catch (const std::system_error& problem) {
      nk::log(nk::LogLevel::Warning, std::string("announcement: ") + problem.what());
      copies_left_ = 1;   // no network now means no network in 60 ms
    }
    if (--copies_left_ == 0) copies_.disarm();
  }

  const Settings& settings_;
  std::uint16_t service_port_;
  nk::UniqueFd socket_;
  nk::TimerFd copies_, join_again_;
  nk::Bytes announcement_;
  int copies_left_ = 0;
  bool joined_ = false, complained_ = false;
};
