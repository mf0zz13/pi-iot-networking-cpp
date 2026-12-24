// Shared by the tests of module 13.
#pragma once
#include <fcntl.h>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <cstdint>
#include <string>
#include <system_error>
#include <utility>

#include <nktest.hpp>

#include "nk/bytes.hpp"
#include "nk/event_loop.hpp"
#include "nk/tcp.hpp"
#include "nk/tcp_server.hpp"
#include "nk/unique_fd.hpp"

using namespace std::chrono_literals;

// Like CHECK, but with an explanation in plain words.
inline void require(bool condition, const std::string& otherwise) {
  if (!condition) throw nktest::Failure{otherwise};
}

// A descriptor that is readable from the start (value 1) or silent (value 0).
inline nk::UniqueFd ready_fd(unsigned value = 1) {
  return nk::UniqueFd(::eventfd(value, EFD_CLOEXEC | EFD_NONBLOCK));
}

inline void drain(int fd) {
  std::uint64_t value = 0;
  require(::read(fd, &value, sizeof value) == ssize_t{sizeof value}, "test problem: drain() found nothing");
}

// Turns the loop until nothing happens for 20 ms.
inline void settle(nk::EventLoop& loop) {
  for (int turn = 0; turn < 5000; ++turn) {
    if (!loop.run_once(20ms)) return;
  }
  throw nktest::Failure{"the loop never came to rest after 5000 turns. Is a descriptor still watched "
                        "for something that nobody handles, for example EPOLLOUT with an empty buffer?"};
}

// One TCP conversation over loopback. `server` is for the code under test, `client` is a plain
// blocking socket that gives up after two seconds.
struct TcpPair {
  nk::UniqueFd server, client;
  TcpPair() {
    const nk::UniqueFd listener = nk::tcp_listen(0);
    client = nk::tcp_connect("127.0.0.1", nk::local_port(listener.get()));
    server = nk::tcp_accept(listener.get()).fd;
    nk::set_io_timeout(client.get(), 2s);
  }
};

inline std::string receive(int fd) {
  nk::Bytes buffer(65536);
  try {
    return nk::to_text(nk::ByteView(buffer).first(nk::recv_some(fd, buffer)));
  } catch (const std::system_error& problem) {
    if (problem.code().value() != EAGAIN) throw;
    throw nktest::Failure{"the client waited 2 seconds and got nothing"};
  }
}
