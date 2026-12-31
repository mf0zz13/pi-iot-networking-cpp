// The Pi's side: streams temperature readings and obeys LED commands, all in SNP frames.
//   snp_node [ADDRESS [PORT]]          without arguments: 127.0.0.1 7009
#include <poll.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <exception>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>

#include "nk/bench.hpp"
#include "nk/framing.hpp"
#include "nk/tcp.hpp"
#include "nk/tcp_server.hpp"
#include "port.hpp"
#include "snp_session.hpp"

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

constexpr std::chrono::milliseconds hello_limit = 5s;        // for the whole Hello, from the start of serve()
constexpr std::chrono::milliseconds send_limit = 5s;         // for a send in which not one byte moves
constexpr std::chrono::milliseconds reading_interval = 2s;

// Receives once, and answers every frame that is complete now. Returns false if the hub has hung
// up. Throws if the hub breaks the rules or the connection breaks.
bool receive_and_answer(int hub, nk::FrameDecoder& decoder, NodeSession& session) {
  // TODO 8: the two loops of lesson 2, or rather the inner one. serve() below is the outer one.
  //         Receive ONCE with nk::recv_some(). 0 bytes: the hub has hung up, return false.
  //         Otherwise feed the decoder with what has arrived, no more. Then, for every frame that is
  //         complete now: ask the session for the answer, and send it as a frame.
  //         Catch nothing. serve() and main() decide what an error means.
  (void)hub;   // delete these three lines
  (void)decoder;
  (void)session;
  throw std::logic_error("TODO 8: receive and answer");
}

// GIVEN. Waits until the hub has sent something, or until the time is up. True: there is something.
bool wait_for_data(int hub, Clock::time_point until) {
  const auto left = std::chrono::ceil<std::chrono::milliseconds>(until - Clock::now());
  pollfd waiter{hub, POLLIN, 0};
  const int ready = ::poll(&waiter, 1, static_cast<int>(std::max(left, 0ms).count()));
  if (ready < 0 && errno != EINTR) nk::throw_errno("poll");
  return ready > 0;
}

// GIVEN. One conversation. Returns when the hub hangs up. Throws like receive_and_answer().
void serve(int hub, nk::Bench& bench) {
  nk::set_io_timeout(hub, send_limit);
  NodeSession session(*bench.red, *bench.yellow, *bench.green);
  nk::FrameDecoder decoder;
  const Clock::time_point hello_deadline = Clock::now() + hello_limit;
  Clock::time_point next_reading = Clock::now();

  while (true) {
    if (!session.ready() && Clock::now() >= hello_deadline) throw nk::ParseError("SNP: no Hello in time");
    if (session.ready() && Clock::now() >= next_reading) {
      const nk::Reading reading = bench.temperature->read();
      nk::send_all(hub, nk::encode_frame({nk::MsgType::Telemetry, telemetry_payload(reading)}));
      next_reading = Clock::now() + reading_interval;
    }
    if (!wait_for_data(hub, session.ready() ? next_reading : hello_deadline)) continue;
    if (!receive_and_answer(hub, decoder, session)) return;
  }
}

// GIVEN. The tests read the first line that the node prints, so do not change it.
int main(int argc, char** argv) {
  const std::string address = argc > 1 ? argv[1] : "127.0.0.1";
  const auto port = parse_port(argc > 2 ? argv[2] : "7009");
  if (argc > 3 || !port) {
    std::cerr << "usage: snp_node [ADDRESS [PORT]]\n";
    return 2;
  }
  try {
    nk::Bench bench = nk::open_bench();
    const nk::UniqueFd listener = nk::tcp_listen(*port, address);
    if (address != "127.0.0.1") {
      std::cerr << "WARNING: SNP has no password and no encryption. Anyone who can reach " << address
                << " can switch these LEDs.\n";
    }
    std::cout << "SNP node on " << address << " port " << nk::local_port(listener.get()) << std::endl;

    while (true) {
      const nk::Accepted hub = nk::tcp_accept(listener.get());
      const std::string peer = hub.peer.to_string();
      std::cout << peer << " connected" << std::endl;
      try {
        serve(hub.fd.get(), bench);
        std::cout << peer << " left" << std::endl;
      } catch (const std::exception& problem) {   // the hub's problem: this conversation is over
        std::cout << peer << " dropped: " << problem.what() << std::endl;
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
