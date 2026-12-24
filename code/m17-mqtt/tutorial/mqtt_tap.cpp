// Sits between an MQTT client and the broker, passes every byte on, and shows what went by.
//   mqtt_tap [LISTEN_PORT [BROKER_PORT]]        default: 1884 1883
// Yellow LED: client -> broker. Green LED: broker -> client. Red LED: no broker.
// Button: pull the cable. Both connections end without a goodbye.
// Simulation (NK_SIM=1): Enter presses the button.
#include <sys/epoll.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <iostream>
#include <span>
#include <string>
#include <utility>

#include "nk/bench.hpp"
#include "nk/bytes.hpp"
#include "nk/event_loop.hpp"
#include "nk/signals.hpp"
#include "nk/tcp.hpp"
#include "nk/tcp_server.hpp"
#include "nk/timer.hpp"

using namespace std::chrono_literals;

// The upper four bits of the first byte of a packet.
std::string packet_name(std::uint8_t first_byte) {
  switch (first_byte >> 4) {
    case 1: return "CONNECT";
    case 2: return "CONNACK";
    case 3: return "PUBLISH";
    case 4: return "PUBACK";
    case 8: return "SUBSCRIBE";
    case 9: return "SUBACK";
    case 12: return "PINGREQ";
    case 13: return "PINGRESP";
    case 14: return "DISCONNECT";
    default: return "type " + std::to_string(first_byte >> 4);
  }
}

class Tap {
 public:
  Tap(nk::EventLoop& loop, nk::Bench& bench, std::uint16_t listen_port, std::uint16_t broker_port)
      : loop_(loop), bench_(bench), broker_port_(broker_port),
        listener_(nk::tcp_listen(listen_port)) {
    loop_.add(listener_.get(), EPOLLIN, [this](std::uint32_t) { welcome(); });
    loop_.add(lights_out_.fd(), EPOLLIN, [this](std::uint32_t) {
      lights_out_.acknowledge();
      bench_.yellow->set(false);
      bench_.green->set(false);
    });
    loop_.add(bench_.button->fd(), EPOLLIN, [this](std::uint32_t) {
      while (const auto event = bench_.button->read_event()) {
        if (event->pressed) hang_up("cable pulled");
      }
    });
    if (bench_.simulated && ::isatty(STDIN_FILENO)) {
      loop_.add(STDIN_FILENO, EPOLLIN, [this](std::uint32_t) {
        std::array<char, 100> ignored;
        if (::read(STDIN_FILENO, ignored.data(), ignored.size()) > 0) hang_up("cable pulled");
        else loop_.remove(STDIN_FILENO);
      });
    }
    std::cout << "tap: port " << nk::local_port(listener_.get()) << " -> broker port " << broker_port_
              << std::endl;
  }

  void hang_up(const std::string& reason) {
    if (!client_) return;
    std::cout << "--- " << reason << " ---" << std::endl;
    loop_.remove(client_.get());   // first out of the loop, then closed
    loop_.remove(broker_.get());
    client_.reset();
    broker_.reset();
  }

 private:
  void welcome() {
    nk::UniqueFd client = nk::tcp_accept(listener_.get()).fd;
    if (client_) return;   // one conversation at a time keeps the output readable
    try {
      broker_ = nk::tcp_connect("localhost", broker_port_);
      bench_.red->set(false);
    } catch (const std::exception& problem) {
      std::cout << "no broker: " << problem.what() << std::endl;
      bench_.red->set(true);
      return;              // `client` closes itself here
    }
    client_ = std::move(client);
    // A side that stops reading may hold us up for 5 seconds, but not for ever.
    nk::set_io_timeout(client_.get(), 5s);
    nk::set_io_timeout(broker_.get(), 5s);
    std::cout << "--- a client has connected ---" << std::endl;
    loop_.add(client_.get(), EPOLLIN, [this](std::uint32_t) {
      pass_on(client_, broker_, "client -> broker", *bench_.yellow);
    });
    loop_.add(broker_.get(), EPOLLIN, [this](std::uint32_t) {
      pass_on(broker_, client_, "broker -> client", *bench_.green);
    });
  }

  void pass_on(const nk::UniqueFd& from, const nk::UniqueFd& to, const std::string& direction,
               nk::OutputPin& led) {
    try {
      std::array<std::uint8_t, 4096> buffer;
      const std::size_t count = nk::recv_some(from.get(), buffer);
      if (count == 0) return hang_up(direction.substr(0, 6) + " closed the connection");
      const nk::ByteView piece = std::span(buffer).first(count);
      nk::send_all(to.get(), piece);
      show(direction, piece);
      led.set(true);
      lights_out_.arm(150ms);
    } catch (const std::exception& problem) {
      hang_up(problem.what());
    }
  }

  // Names the packet at the start of the piece. A piece is whatever recv() returned: it can hold
  // several packets, or the middle of a long one. Cutting them properly is your job in the lab.
  static void show(const std::string& direction, nk::ByteView piece) {
    std::cout << direction << "  " << packet_name(piece[0]) << ", " << piece.size() << " bytes\n"
              << nk::hexdump(piece.first(std::min<std::size_t>(piece.size(), 64))) << std::flush;
  }

  nk::EventLoop& loop_;
  nk::Bench& bench_;
  std::uint16_t broker_port_;
  nk::UniqueFd listener_, client_, broker_;
  nk::TimerFd lights_out_;
};

int main(int argc, char** argv) {
  try {
    const auto port = [&](int index, int fallback) {
      return static_cast<std::uint16_t>(argc > index ? std::stoi(argv[index]) : fallback);
    };
    nk::SignalFd signals({SIGINT, SIGTERM});
    nk::Bench bench = nk::open_bench();
    nk::EventLoop loop;
    Tap tap(loop, bench, port(1, 1884), port(2, 1883));
    loop.add(signals.fd(), EPOLLIN, [&](std::uint32_t) {
      if (signals.read_signal()) loop.stop();
    });
    loop.run();
    tap.hang_up("tap stopped");
    for (nk::OutputPin* led : {bench.red.get(), bench.yellow.get(), bench.green.get()}) led->set(false);
  } catch (const std::exception& problem) {
    std::cerr << "mqtt_tap: " << problem.what() << "\n";
    return 1;
  }
}
