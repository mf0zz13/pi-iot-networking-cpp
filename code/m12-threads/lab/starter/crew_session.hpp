// Lab 12 — what one worker does with one client. Several workers run this at the same time.
#pragma once
#include <array>
#include <chrono>
#include <cstdint>
#include <iomanip>
#include <mutex>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>

#include "nk/bench.hpp"
#include "nk/bytes.hpp"
#include "nk/framing.hpp"
#include "nk/tcp.hpp"

// There is one breadboard and there are many workers.
struct Desk {
  explicit Desk(nk::Bench parts) : bench(std::move(parts)) {}
  std::mutex mutex;   // guards bench
  nk::Bench bench;
};

// GIVEN. Carries out "temp", "led red on", "led green off" … and returns the reply.
// Not safe for several threads at once: the caller must hold the desk's mutex.
inline std::string run_command(const std::string& line, nk::Bench& bench) {
  std::istringstream words(line);
  std::string verb, colour, state;
  words >> verb >> colour >> state;
  if (verb == "temp") {
    std::ostringstream reply;
    reply << "OK " << std::fixed << std::setprecision(1) << bench.temperature->read().value << " C";
    return reply.str();
  }
  if (verb == "led" && (state == "on" || state == "off")) {
    nk::OutputPin* led = nullptr;
    if (colour == "red") led = bench.red.get();
    if (colour == "yellow") led = bench.yellow.get();
    if (colour == "green") led = bench.green.get();
    if (led == nullptr) return "ERR no such led";
    led->set(state == "on");
    return "OK " + colour + " " + state;
  }
  return "ERR unknown command";
}

// Talks to one client until it hangs up. A client that stays silent for `idle` makes recv_some
// throw, and the exception ends this conversation only.
inline void serve_client(int fd, Desk& desk, std::chrono::milliseconds idle) {
  nk::set_io_timeout(fd, idle);
  nk::LineDecoder lines(128);
  std::array<std::uint8_t, 256> buffer;
  while (true) {
    const std::size_t count = nk::recv_some(fd, buffer);
    if (count == 0) return;
    lines.feed(std::span(buffer).first(count));
    while (const std::optional<std::string> line = lines.next()) {
      std::string reply;
      // TODO 8: get the reply from run_command() while you hold desk.mutex, and only then.
      //         send_all() may have to wait for a slow client, so nobody may hold the mutex there.
      (void)desk;
      throw std::logic_error("TODO 8: serve_client");
      nk::send_all(fd, nk::as_bytes(reply + "\n"));
    }
  }
}
