// One thread means: while one part waits, all parts wait. How long? We measure it.
// A heartbeat ticks every 100 ms. After one second, a part connects to a server that says nothing.
//   loop_stall [LIMIT_MS]                  default: 1500
#include <sys/epoll.h>

#include <algorithm>
#include <chrono>
#include <iostream>
#include <memory>
#include <string>

#include "nk/connect.hpp"
#include "nk/event_loop.hpp"
#include "nk/mqtt.hpp"
#include "nk/stream.hpp"
#include "nk/tcp_server.hpp"
#include "nk/timer.hpp"

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using Ms = std::chrono::milliseconds;

int main(int argc, char** argv) {
  const Ms limit(argc > 1 ? std::stoi(argv[1]) : 1500);
  // The kernel accepts the connection for us. The program behind it never answers: a frozen broker.
  const nk::UniqueFd silent = nk::tcp_listen(0);

  nk::EventLoop loop;
  nk::TimerFd heartbeat, connect, end;
  Clock::time_point last = Clock::now();
  Ms longest = 0ms;
  loop.add(heartbeat.fd(), EPOLLIN, [&](std::uint32_t) {
    const std::uint64_t missed = heartbeat.acknowledge() - 1;
    const auto gap = std::chrono::duration_cast<Ms>(Clock::now() - last);
    last = Clock::now();
    longest = std::max(longest, gap);
    if (missed > 0) std::cout << "heartbeat after " << gap.count() << " ms, " << missed << " missed\n";
  });
  loop.add(connect.fd(), EPOLLIN, [&](std::uint32_t) {
    connect.acknowledge();
    std::cout << "connecting ..." << std::endl;
    try {
      auto fd = nk::tcp_connect_timeout("127.0.0.1", nk::local_port(silent.get()), limit);
      nk::MqttClient client(std::make_unique<nk::TcpStream>(std::move(fd)), {.client_id = "stall"});
      client.connect(limit);
    } catch (const std::exception& problem) {
      std::cout << "... " << problem.what() << std::endl;
    }
  });
  loop.add(end.fd(), EPOLLIN, [&](std::uint32_t) { loop.stop(); });

  heartbeat.arm(100ms, 100ms);
  connect.arm(1s);
  end.arm(1500ms + limit);
  loop.run();
  std::cout << "longest gap between two heartbeats: " << longest.count() << " ms\n";
}
