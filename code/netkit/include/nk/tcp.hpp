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
  int last_error = 0;
  for (const SocketAddress& address : resolve(host, port, SOCK_STREAM)) {
    // SOCK_CLOEXEC: programs that we start later must not inherit this connection.
    UniqueFd fd(::socket(address.family(), SOCK_STREAM | SOCK_CLOEXEC, 0));
    if (!fd) {
      last_error = errno;   // for example, this machine has no IPv6
      continue;
    }
    last_error = detail::connect_socket(fd.get(), address);
    if (last_error == 0) return fd;
  }
  const std::string what = "connect to " + host + ':' + std::to_string(port);
  errno = last_error;   // only now: making the text may change errno, and so may ~UniqueFd
  throw_errno(what);
}

// After this, a send or receive that makes no progress for `timeout` fails with EAGAIN.
// Without it a silent peer can block the program for ever. Zero switches the timeout off.
inline void set_io_timeout(int fd, std::chrono::milliseconds timeout) {
  timeval tv{};
  tv.tv_sec = static_cast<time_t>(timeout.count() / 1000);
  tv.tv_usec = static_cast<suseconds_t>(timeout.count() % 1000 * 1000);
  if (::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv) < 0) throw_errno("SO_RCVTIMEO");
  if (::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv) < 0) throw_errno("SO_SNDTIMEO");
}

// send() may accept only a part of the data, so keep going until everything is handed over.
// "Handed over" means the kernel has it, not that the peer has read it.
inline void send_all(int fd, ByteView data) {
  while (!data.empty()) {
    // MSG_NOSIGNAL: if the peer has gone we want the error EPIPE. The default is the signal
    // SIGPIPE, which kills the whole program.
    const ssize_t sent = ::send(fd, data.data(), data.size(), MSG_NOSIGNAL);
    if (sent < 0) {
      if (errno == EINTR) continue;
      throw_errno("send");
    }
    data = data.subspan(static_cast<std::size_t>(sent));
  }
}

// Waits for data and returns how many bytes arrived: anything from 1 to buffer.size(),
// because TCP is a stream and does not keep message boundaries. 0 = the peer closed.
inline std::size_t recv_some(int fd, std::span<std::uint8_t> buffer) {
  // recv() with an empty buffer returns 0, which would look like "the peer closed".
  if (buffer.empty()) throw std::invalid_argument("recv_some: empty buffer");
  while (true) {
    const ssize_t received = ::recv(fd, buffer.data(), buffer.size(), 0);
    if (received >= 0) return static_cast<std::size_t>(received);
    if (errno != EINTR) throw_errno("recv");
  }
}

}  // namespace nk
