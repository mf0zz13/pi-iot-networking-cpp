// The Pi's side: streams temperature readings and obeys LED commands, all in SNP frames.
//   lab_snp_node [address] [port]      default: 127.0.0.1 7009
#include <poll.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>

#include "nk/bench.hpp"
#include "nk/framing.hpp"
#include "nk/tcp.hpp"
#include "nk/tcp_server.hpp"
#include "snp_session.hpp"

using Clock = std::chrono::steady_clock;
using std::chrono::milliseconds;

constexpr milliseconds hello_limit{5000};       // a client that says nothing may not stay
constexpr milliseconds reading_interval{2000};

// Waits until the client sent something, or until the time is up. True = there is data.
bool wait_for_data(int client, Clock::time_point until) {
  const auto left = std::chrono::ceil<milliseconds>(until - Clock::now());
  pollfd waiter{client, POLLIN, 0};
  const int ready = ::poll(&waiter, 1, static_cast<int>(std::max<std::int64_t>(left.count(), 0)));
  if (ready < 0 && errno != EINTR) nk::throw_errno("poll");
  return ready > 0;
}

// Returns when the client closes. Throws when it breaks the rules or the connection breaks.
void serve(int client, nk::Bench& bench) {
  nk::set_io_timeout(client, milliseconds(5000));   // a client that never reads may not stay either
  NodeSession session(*bench.red, *bench.yellow, *bench.green);
  nk::FrameDecoder decoder;
  std::array<std::uint8_t, 2048> chunk{};
  const Clock::time_point hello_deadline = Clock::now() + hello_limit;
  Clock::time_point next_reading = Clock::now();

  while (true) {
    if (!session.ready() && Clock::now() >= hello_deadline) throw nk::ParseError("SNP: no Hello in time");
    if (session.ready() && Clock::now() >= next_reading) {
      const nk::Reading reading = bench.temperature->read();
      nk::send_all(client, nk::encode_frame({nk::MsgType::Telemetry, telemetry_payload(reading)}));
      next_reading = Clock::now() + reading_interval;
    }

    if (!wait_for_data(client, session.ready() ? next_reading : hello_deadline)) continue;
    const std::size_t n = nk::recv_some(client, chunk);
    if (n == 0) return;
    decoder.feed(nk::ByteView(chunk).first(n));
    while (const auto frame = decoder.next()) {
      nk::send_all(client, nk::encode_frame(session.handle(*frame)));
    }
  }
}

int main(int argc, char** argv) {
  try {
    const std::string address = argc > 1 ? argv[1] : "127.0.0.1";
    const int port = argc > 2 ? std::stoi(argv[2]) : 7009;
    nk::Bench bench = nk::open_bench();
    const nk::UniqueFd listener = nk::tcp_listen(static_cast<std::uint16_t>(port), address);
    std::cout << "SNP node on " << address << " port " << nk::local_port(listener.get()) << std::endl;

    while (true) {
      const nk::Accepted client = nk::tcp_accept(listener.get());
      std::cout << client.peer.to_string() << " connected" << std::endl;
      try {
        serve(client.fd.get(), bench);
        std::cout << client.peer.to_string() << " left" << std::endl;
      } catch (const std::exception& problem) {
        // One bad client must not stop the node.
        std::cout << client.peer.to_string() << " dropped: " << problem.what() << std::endl;
      }
      // Whoever switched the lights on is gone. Do not leave them on without an owner.
      bench.red->set(false);
      bench.yellow->set(false);
      bench.green->set(false);
    }
  } catch (const std::exception& problem) {
    std::cerr << "snp_node: " << problem.what() << "\n";
    return 1;
  }
}
