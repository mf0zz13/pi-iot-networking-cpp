// M13 — reading and writing without ever waiting.
#pragma once
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>

#include "nk/bytes.hpp"
#include "nk/error.hpp"

namespace nk {

inline void set_nonblocking(int fd) {
  // TODO 1: read the descriptor's flags, add O_NONBLOCK, and write them back. The flags that
  //         were set before must stay set. If fcntl fails, throw_errno("fcntl O_NONBLOCK").
  throw std::logic_error("TODO 1: set_nonblocking, descriptor " + std::to_string(fd));
}

// WouldBlock is not a failure. It means "nothing to do now, ask again when epoll says so".
enum class IoStatus { Ok, WouldBlock, Closed };

struct IoResult {
  IoStatus status;
  std::size_t count;   // bytes moved; 0 unless the status is Ok
};

namespace detail {

// GIVEN. Turns the errno of a failed read or write into a result. A client that vanishes is an
// everyday event for a server, so it is reported as Closed. Only a real fault (usually a bug
// in our own program, such as EBADF) becomes an exception.
inline IoResult io_failure(const char* what) {
  switch (errno) {
    case EAGAIN:
      return {IoStatus::WouldBlock, 0};
    case ECONNRESET:      // the peer crashed, or closed while data was still on the way
    case EPIPE:           // we wrote after the peer had closed
    case ETIMEDOUT:       // the peer stopped answering
    case EHOSTUNREACH:    // the network between us is gone
    case ENETUNREACH:
      return {IoStatus::Closed, 0};
    default:
      throw_errno(what);
  }
}

}  // namespace detail

// Works on any non-blocking descriptor: sockets, pipes, GPIO lines, timers.
inline IoResult read_nonblocking(int fd, std::span<std::uint8_t> buffer) {
  // read() into an empty buffer returns 0, which would look like "the peer closed".
  if (buffer.empty()) throw std::invalid_argument("read_nonblocking: empty buffer");
  // TODO 2: call read() once and turn its answer into an IoResult:
  //           more than 0 → Ok and the count     0 → Closed, count 0
  //           failed      → detail::io_failure("read") (above) knows what the errno means,
  //                         but after EINTR call read() again.
  throw std::logic_error("TODO 2: read_nonblocking, descriptor " + std::to_string(fd));
}

// GIVEN. Sockets only, because only send() can switch off SIGPIPE. May take just a part of the data:
// look at count, and keep the rest for later.
inline IoResult write_nonblocking(int fd, ByteView data) {
  while (true) {
    const ssize_t n = ::send(fd, data.data(), data.size(), MSG_NOSIGNAL);
    if (n >= 0) return {IoStatus::Ok, static_cast<std::size_t>(n)};
    if (errno != EINTR) return detail::io_failure("send");
  }
}

}  // namespace nk
