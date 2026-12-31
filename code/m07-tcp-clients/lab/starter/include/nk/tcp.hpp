// M07 — the client side of TCP.
#pragma once
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>

#include "nk/address.hpp"
#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

namespace nk {

namespace detail {

// Returns 0 when connected, otherwise the errno value.
inline int connect_socket(int fd, const SocketAddress& address) {
  if (::connect(fd, address.data(), address.length) == 0) return 0;
  if (errno != EINTR) return errno;

  // A signal interrupted the wait, but the kernel goes on connecting in the background.
  // Calling connect() again may fail with EALREADY, so wait until the socket is writable
  // and then ask how the attempt ended.
  pollfd waiter{fd, POLLOUT, 0};
  while (::poll(&waiter, 1, -1) < 0) {
    if (errno != EINTR) return errno;
  }
  int error = 0;
  socklen_t length = sizeof error;
  if (::getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &length) < 0) return errno;
  return error;
}

}  // namespace detail

// Connects to the first address of `host` that answers.
inline UniqueFd tcp_connect(const std::string& host, std::uint16_t port) {
  // TODO 5: for each address from resolve(): create a socket of that address's family, with
  //         SOCK_STREAM | SOCK_CLOEXEC, and connect it with detail::connect_socket() (above).
  //         The first success is the result. If one step fails, remember its errno value and
  //         try the next address. When none is left:
  //         make the text "connect to HOST:PORT", THEN put the remembered value back into
  //         errno, then throw_errno(text).
  throw std::logic_error("TODO 5: tcp_connect to " + host + ':' + std::to_string(port));
}

// After this, a send or receive that makes no progress for `timeout` fails with EAGAIN.
// Without it a silent peer can block the program for ever. Zero switches the timeout off.
inline void set_io_timeout(int fd, std::chrono::milliseconds timeout) {
  // TODO 6: split the milliseconds into seconds and MICROseconds in a timeval, and set it for
  //         both directions: SO_RCVTIMEO and SO_SNDTIMEO. If setsockopt fails, throw_errno.
  throw std::logic_error("TODO 6: set_io_timeout, descriptor " + std::to_string(fd) + ", " +
                         std::to_string(timeout.count()) + " ms");
}

// send() may accept only a part of the data, so keep going until everything is handed over.
// "Handed over" means the kernel has it, not that the peer has read it.
inline void send_all(int fd, ByteView data) {
  // TODO 7: call send() until no data is left, each time offering only what has not been
  //         accepted yet. EINTR: call again. Any other error: throw_errno("send").
  //         A peer that has gone must give an error (EPIPE or ECONNRESET, whatever errno
  //         says), and must not kill the program.
  throw std::logic_error("TODO 7: send_all, descriptor " + std::to_string(fd) + ", " +
                         std::to_string(data.size()) + " bytes");
}

// Waits for data and returns how many bytes arrived: anything from 1 to buffer.size(),
// because TCP is a stream and does not keep message boundaries. 0 = the peer closed.
inline std::size_t recv_some(int fd, std::span<std::uint8_t> buffer) {
  // recv() with an empty buffer returns 0, which would look like "the peer closed".
  if (buffer.empty()) throw std::invalid_argument("recv_some: empty buffer");
  // TODO 8: one successful recv() is enough: return its count, even if the buffer is not full.
  //         EINTR: call again. Any other error, a timeout included: throw_errno("recv").
  throw std::logic_error("TODO 8: recv_some, descriptor " + std::to_string(fd));
}

}  // namespace nk
