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

#include "nk/bytes.hpp"
#include "nk/error.hpp"

namespace nk {

inline void set_nonblocking(int fd) {
  // Read the flags first and add one bit. Setting O_NONBLOCK alone would erase the others.
  const int flags = ::fcntl(fd, F_GETFL);
  if (flags < 0 || ::fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) throw_errno("fcntl O_NONBLOCK");
}

// WouldBlock is not a failure. It means "nothing to do now, ask again when epoll says so".
enum class IoStatus { Ok, WouldBlock, Closed };

struct IoResult {
  IoStatus status;
  std::size_t count;   // bytes moved; 0 unless the status is Ok
};

namespace detail {

// Turns the errno of a failed read or write into a result. A client that vanishes is an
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
  while (true) {
    const ssize_t n = ::read(fd, buffer.data(), buffer.size());
    if (n > 0) return {IoStatus::Ok, static_cast<std::size_t>(n)};
    if (n == 0) return {IoStatus::Closed, 0};
    if (errno != EINTR) return detail::io_failure("read");
  }
}

// Sockets only, because only send() can switch off SIGPIPE. May take just a part of the data:
// look at count, and keep the rest for later.
inline IoResult write_nonblocking(int fd, ByteView data) {
  while (true) {
    const ssize_t n = ::send(fd, data.data(), data.size(), MSG_NOSIGNAL);
    if (n >= 0) return {IoStatus::Ok, static_cast<std::size_t>(n)};
    if (errno != EINTR) return detail::io_failure("send");
  }
}

}  // namespace nk
