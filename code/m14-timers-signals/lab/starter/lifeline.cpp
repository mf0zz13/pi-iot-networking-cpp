// A node that nobody has to restart. It keeps one connection to a hub alive, notices when the
// hub has gone, and comes back by itself. This file is complete: it runs on YOUR four headers.
//   lifeline HOST PORT [FIRST_DELAY_MS LONGEST_DELAY_MS]        default: 1000 and 60000
//
// green           the hub answers
// yellow          connecting, or connected but no answer yet
// yellow and red  the last attempt failed, waiting for the next one
//
// The button means "do not wait, try now".
#include <chrono>
#include <csignal>
#include <cstdint>
#include <iostream>
#include <memory>
#include <string>

#include "nk/backoff.hpp"
#include "nk/bench.hpp"
#include "nk/connect.hpp"
#include "nk/connection.hpp"
#include "nk/event_loop.hpp"
#include "nk/framing.hpp"
#include "nk/signals.hpp"
#include "nk/timer.hpp"

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

constexpr auto kConnectLimit = 2s;       // the whole loop stands still while we connect
constexpr auto kHeartbeat = 1s;
constexpr auto kSilenceLimit = 3500ms;   // three answers missing

class Lifeline {
 public:
  Lifeline(nk::EventLoop& loop, nk::Bench& bench, std::string host, std::uint16_t port,
           nk::Backoff backoff)
      : loop_(loop), bench_(bench), host_(std::move(host)), port_(port), backoff_(backoff) {
    loop_.add(retry_.fd(), EPOLLIN, [this](std::uint32_t) {
      retry_.acknowledge();
      connect();
    });
    loop_.add(heartbeat_.fd(), EPOLLIN, [this](std::uint32_t) {
      heartbeat_.acknowledge();
      beat();
    });
    loop_.add(bench_.button->fd(), EPOLLIN, [this](std::uint32_t) {
      while (const auto event = bench_.button->read_event()) {
        if (event->pressed && !connection_) retry_.arm(0ms);
      }
    });
    retry_.arm(0ms);   // the first attempt is a "retry" as well: one path for all of them
  }

  void stop() {
    stopping_ = true;
    if (connection_) connection_->close();
    show(false, false, false);
  }

 private:
  void connect() {
    show(false, true, false);
    std::cout << "connecting to " << host_ << ':' << port_ << std::endl;
    try {
      nk::UniqueFd fd = nk::tcp_connect_timeout(host_, port_, kConnectLimit);
      nk::enable_keepalive(fd.get());   // a second safety net, below the heartbeats
      decoder_ = {};                    // the old connection may have left half a frame in it
      online_ = false;
      last_heard_ = Clock::now();
      connection_ = nk::Connection::create(
          loop_, std::move(fd), [this](nk::Connection&, nk::ByteView data) { hear(data); },
          [this](nk::Connection&) {
            connection_.reset();
            heartbeat_.disarm();
            if (!stopping_) wait_for_retry("connection lost");
          });
      heartbeat_.arm(0ms, kHeartbeat);
    } catch (const std::exception& problem) {   // system_error, or runtime_error from resolve()
      wait_for_retry(problem.what());
    }
  }

  void hear(nk::ByteView data) {
    try {
      decoder_.feed(data);
      while (decoder_.next()) {   // any whole frame is a sign of life
        last_heard_ = Clock::now();
        if (online_) continue;
        online_ = true;
        // Only now. A frozen hub still accepts connections: its kernel does that. If a connect
        // were enough to start again from the first delay, we would knock on it all day long.
        backoff_.reset();
        show(false, false, true);
        std::cout << "online" << std::endl;
      }
    } catch (const nk::ParseError& problem) {
      std::cout << "the hub talks nonsense: " << problem.what() << std::endl;
      connection_->close();
    }
  }

  void beat() {
    if (!connection_) return;
    if (Clock::now() - last_heard_ > kSilenceLimit) {
      std::cout << "the hub is silent" << std::endl;
      connection_->close();
    } else {
      connection_->send(nk::encode_frame({nk::MsgType::Ping, {}}));
    }
  }

  void wait_for_retry(const std::string& reason) {
    show(true, true, false);
    const auto delay = backoff_.next();
    std::cout << reason << "\n  failure " << backoff_.attempts() << ", next try in "
              << delay.count() << " ms" << std::endl;
    retry_.arm(delay);
  }

  void show(bool red, bool yellow, bool green) {
    bench_.red->set(red);
    bench_.yellow->set(yellow);
    bench_.green->set(green);
  }

  nk::EventLoop& loop_;
  nk::Bench& bench_;
  std::string host_;
  std::uint16_t port_;
  nk::Backoff backoff_;
  nk::TimerFd retry_, heartbeat_;
  std::shared_ptr<nk::Connection> connection_;   // null = not connected
  nk::FrameDecoder decoder_;
  Clock::time_point last_heard_;
  bool online_ = false;
  bool stopping_ = false;
};

int main(int argc, char** argv) {
  if (argc != 3 && argc != 5) {
    std::cerr << "usage: lifeline HOST PORT [FIRST_DELAY_MS LONGEST_DELAY_MS]\n";
    return 2;
  }
  try {
    nk::SignalFd signals({SIGINT, SIGTERM});   // first, before anything could start a thread
    const std::chrono::milliseconds first(argc == 5 ? std::stol(argv[3]) : 1'000);
    const std::chrono::milliseconds longest(argc == 5 ? std::stol(argv[4]) : 60'000);

    nk::Bench bench = nk::open_bench();
    nk::EventLoop loop;
    Lifeline lifeline(loop, bench, argv[1], static_cast<std::uint16_t>(std::stoi(argv[2])),
                      nk::Backoff(first, longest));
    loop.add(signals.fd(), EPOLLIN, [&](std::uint32_t) {
      while (const auto number = signals.read_signal()) {
        std::cout << "signal " << *number << ", stopping" << std::endl;
        lifeline.stop();
        loop.stop();
      }
    });
    loop.run();
    std::cout << "goodbye" << std::endl;
    return 0;
  } catch (const std::exception& problem) {
    std::cerr << "lifeline: " << problem.what() << "\n";
    return 1;
  }
}
