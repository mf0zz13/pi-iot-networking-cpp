// Shared by the tests of module 17.
#pragma once
#include <sys/socket.h>

#include <chrono>
#include <cstdio>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <nktest.hpp>

#include "nk/mqtt.hpp"
#include "process.hpp"

using namespace std::chrono_literals;
using nk::Bytes;
using nk::MqttMessage;
using nk::MqttOptions;
using nk::ParseError;

// Like CHECK, but with an explanation in plain words.
inline void require(bool condition, const std::string& otherwise) {
  if (!condition) throw nktest::Failure{otherwise};
}

inline Bytes bytes(std::string_view text) { return Bytes(text.begin(), text.end()); }

inline std::string hex(const Bytes& data) {
  std::string out;
  for (const std::uint8_t byte : data) {
    char two[4];
    std::snprintf(two, sizeof two, "%02x ", unsigned{byte});
    out += two;
  }
  return out.empty() ? "(nothing)" : out;
}

inline void same_bytes(const std::string& what, const Bytes& got, const Bytes& expected) {
  if (got == expected) return;
  std::size_t at = 0;
  while (at < got.size() && at < expected.size() && got[at] == expected[at]) ++at;
  throw nktest::Failure{what + " is wrong from byte " + std::to_string(at) + " on\n        got:      " +
                        hex(got) + "\n        expected: " + hex(expected)};
}

inline MqttOptions options(const std::string& id, std::chrono::seconds keep_alive = 30s) {
  MqttOptions o;
  o.client_id = id;
  o.keep_alive = keep_alive;
  return o;
}

// A broker that the test plays by hand, over a pair of connected sockets. It has already
// accepted the client: `first_answer` waits in the socket.
struct Fake {
  explicit Fake(const MqttOptions& o = options("t"), const Bytes& first_answer = {0x20, 2, 0, 0}) {
    int fds[2];
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds) < 0) nk::throw_errno("socketpair");
    broker.reset(fds[1]);
    nk::set_io_timeout(broker.get(), 1s);
    client = std::make_unique<nk::MqttClient>(
        std::make_unique<nk::TcpStream>(nk::UniqueFd(fds[0])), o);
    say(first_answer);
  }
  void say(const Bytes& data) { nk::send_all(broker.get(), data); }

  // The next `count` bytes from the client, or fewer if it stays silent for a second.
  Bytes hear(std::size_t count) {
    Bytes data(count);
    std::size_t have = 0;
    try {
      while (have < count) {
        const std::size_t n = nk::recv_some(broker.get(), std::span(data).subspan(have));
        if (n == 0) break;
        have += n;
      }
    } catch (const std::system_error&) {   // the timeout: report what we have
    }
    data.resize(have);
    return data;
  }
  void connect() {
    client->connect(1s);
    hear(nk::encode_connect(options("t")).size());
  }
  // True if the client has sent nothing that we have not read yet.
  bool silent() { return !nk::detail::wait_ready(broker.get(), POLLIN, nk::detail::Clock::now() + 20ms); }

  nk::UniqueFd broker;
  std::unique_ptr<nk::MqttClient> client;
};
