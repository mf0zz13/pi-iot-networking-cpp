// The desk that knows which nodes are alive. Nodes send a Ping frame about once a second.
//   pulse_desk [PORT [BIND_ADDRESS]]        default: 5140 on 127.0.0.1
//
// green   every node was heard from in the last 2.5 seconds
// yellow  at least one node is late
// red     a node was given up; press the button to clear the alarm
#include <sys/signalfd.h>
#include <sys/timerfd.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "nk/bench.hpp"
#include "nk/connection.hpp"
#include "nk/event_loop.hpp"
#include "nk/framing.hpp"
#include "nk/tcp_server.hpp"

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

constexpr auto kLate = 2500ms;   // both limits lie between two ticks, never on one
constexpr auto kLost = 5500ms;
constexpr std::size_t kMaxNodes = 100;

struct Node {
  std::shared_ptr<nk::Connection> connection;
  std::string name;
  Clock::time_point last_heard;
  nk::FrameDecoder decoder;
};

nk::UniqueFd every_second() {
  nk::UniqueFd timer(::timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC));
  if (!timer) nk::throw_errno("timerfd_create");
  itimerspec setting{};
  setting.it_value.tv_sec = 1;
  setting.it_interval.tv_sec = 1;
  if (::timerfd_settime(timer.get(), 0, &setting, nullptr) < 0) nk::throw_errno("timerfd_settime");
  return timer;
}

nk::UniqueFd stop_requests() {
  sigset_t wanted;
  sigemptyset(&wanted);
  sigaddset(&wanted, SIGINT);
  sigaddset(&wanted, SIGTERM);
  errno = ::pthread_sigmask(SIG_BLOCK, &wanted, nullptr);
  if (errno != 0) nk::throw_errno("pthread_sigmask");
  nk::UniqueFd signals(::signalfd(-1, &wanted, SFD_NONBLOCK | SFD_CLOEXEC));
  if (!signals) nk::throw_errno("signalfd");
  return signals;
}

int run(std::uint16_t port, const std::string& address) {
  const nk::UniqueFd signals = stop_requests();   // before everything else
  const nk::Bench bench = nk::open_bench();
  const nk::UniqueFd listener = nk::tcp_listen(port, address);
  nk::EventLoop loop;
  std::map<int, Node> nodes;   // the key is the descriptor of the connection

  loop.add(signals.get(), EPOLLIN, [&](std::uint32_t) {
    signalfd_siginfo info{};
    if (::read(signals.get(), &info, sizeof info) < 0) nk::throw_errno("read signalfd");
    std::cout << "stopping: " << ::strsignal(static_cast<int>(info.ssi_signo)) << std::endl;
    loop.stop();
  });

  const auto on_data = [&](nk::Connection& connection, nk::ByteView data) {
    Node& node = nodes.at(connection.fd());
    try {
      node.decoder.feed(data);
      while (const auto frame = node.decoder.next()) {
        node.last_heard = Clock::now();   // any whole frame is a sign of life
        if (frame->type == nk::MsgType::Ping) {
          connection.send(nk::encode_frame({nk::MsgType::Pong, frame->payload}));
        }
      }
    } catch (const nk::ParseError& problem) {
      std::cout << node.name << " talks nonsense: " << problem.what() << std::endl;
      connection.close();
    }
  };
  const auto on_close = [&](nk::Connection& connection) {
    std::cout << nodes.at(connection.fd()).name << " is gone" << std::endl;
    nodes.erase(connection.fd());
  };

  nk::set_nonblocking(listener.get());
  loop.add(listener.get(), EPOLLIN, [&](std::uint32_t) {
    try {
      nk::Accepted visitor = nk::tcp_accept(listener.get());
      if (nodes.size() >= kMaxNodes) return;   // `visitor` goes out of scope: closed
      const auto connection =
          nk::Connection::create(loop, std::move(visitor.fd), on_data, on_close);
      const std::string name = visitor.peer.to_string();
      nodes.emplace(connection->fd(), Node{connection, name, Clock::now(), {}});
      std::cout << name << " is here" << std::endl;
    } catch (const std::system_error& problem) {
      if (problem.code().value() != EAGAIN) throw;   // the visitor left before we looked
    }
  });

  const nk::UniqueFd timer = every_second();
  loop.add(timer.get(), EPOLLIN, [&](std::uint32_t) {
    std::uint64_t expirations = 0;
    if (::read(timer.get(), &expirations, sizeof expirations) < 0) nk::throw_errno("read timer");

    std::vector<std::shared_ptr<nk::Connection>> lost;
    bool somebody_is_late = false;
    for (const auto& [fd, node] : nodes) {
      const auto silence = Clock::now() - node.last_heard;
      if (silence > kLost) {
        std::cout << node.name << " has been silent for too long" << std::endl;
        lost.push_back(node.connection);
      } else if (silence > kLate) {
        somebody_is_late = true;
      }
    }
    for (const auto& connection : lost) {   // not above: close() erases from the map
      bench.red->set(true);
      connection->close();
    }
    bench.yellow->set(somebody_is_late);
    bench.green->set(!nodes.empty() && !somebody_is_late);
  });

  loop.add(bench.button->fd(), EPOLLIN, [&](std::uint32_t) {
    while (const auto event = bench.button->read_event()) {
      if (event->pressed) bench.red->set(false);
    }
  });

  std::cout << "desk open on port " << nk::local_port(listener.get()) << std::endl;
  loop.run();

  bench.red->set(false);
  bench.yellow->set(false);
  bench.green->set(false);
  std::cout << "desk closed, LEDs off" << std::endl;
  return 0;
}

int main(int argc, char** argv) {
  try {
    return run(static_cast<std::uint16_t>(argc > 1 ? std::stoi(argv[1]) : 5140),
               argc > 2 ? argv[2] : "127.0.0.1");
  } catch (const std::exception& problem) {
    std::cerr << "pulse_desk: " << problem.what() << "\n";
    return 1;
  }
}
