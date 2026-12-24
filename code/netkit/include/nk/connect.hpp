// M14 — connecting with a time limit, and noticing a peer that has silently gone.
#pragma once
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

#include "nk/address.hpp"
#include "nk/error.hpp"
#include "nk/nonblocking.hpp"
#include "nk/unique_fd.hpp"

namespace nk {

namespace detail {

using Clock = std::chrono::steady_clock;

// Waits until fd is ready for `events` (POLLIN or POLLOUT). Returns false if the deadline came
// first. A deadline, not a duration: when a signal interrupts poll() we have to call it again,
// and must not start counting from the beginning.
inline bool wait_ready(int fd, short events, Clock::time_point deadline) {
  while (true) {
    // Round up. Rounding 0.4 ms down to 0 would turn the last bit of waiting into a busy loop.
    const auto left = std::chrono::ceil<std::chrono::milliseconds>(deadline - Clock::now());
    const auto wait_ms = std::clamp<std::chrono::milliseconds::rep>(left.count(), 0, 3'600'000);
    pollfd entry{fd, events, 0};
    const int count = ::poll(&entry, 1, static_cast<int>(wait_ms));
    if (count > 0) return true;    // also for an error: the next read or write will report it
    if (count < 0 && errno != EINTR) throw_errno("poll");
    if (count == 0 && Clock::now() >= deadline) return false;
  }
}

inline void set_blocking(int fd) {
  const int flags = ::fcntl(fd, F_GETFL);
  if (flags < 0 || ::fcntl(fd, F_SETFL, flags & ~O_NONBLOCK) < 0) throw_errno("fcntl");
}

// Returns 0 if the non-blocking socket got connected before the deadline, otherwise an errno.
inline int connect_until(int fd, const SocketAddress& address, Clock::time_point deadline) {
  if (::connect(fd, address.data(), address.length) == 0) return 0;
  // EINPROGRESS: the kernel has started the TCP handshake and works on it in the background.
  // After EINTR it does exactly the same.
  if (errno != EINPROGRESS && errno != EINTR) return errno;
  if (!wait_ready(fd, POLLOUT, deadline)) return ETIMEDOUT;
  // "Writable" only says that the attempt is over. SO_ERROR says how it ended.
  int error = 0;
  socklen_t size = sizeof error;
  if (::getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &size) < 0) return errno;
  return error;
}

}  // namespace detail

// Like tcp_connect(), but gives up after `timeout`. Left alone, Linux keeps trying to reach a
// silent address for about two minutes. The returned socket is an ordinary blocking one.
// Throws system_error, with ETIMEDOUT if the time ran out. The limit does not include the DNS
// lookup, which has its own limits inside the C library.
inline UniqueFd tcp_connect_timeout(const std::string& host, std::uint16_t port,
                                    std::chrono::milliseconds timeout) {
  const std::vector<SocketAddress> addresses = resolve(host, port, SOCK_STREAM);
  const auto deadline = detail::Clock::now() + timeout;
  int last_error = 0;
  for (std::size_t i = 0; i < addresses.size(); ++i) {
    // Give every address a fair share of the time that is left. Otherwise a broken IPv6 route
    // uses up everything before the IPv4 address, which works, gets its turn.
    const auto now = detail::Clock::now();
    const auto share = (deadline - now) / static_cast<int>(addresses.size() - i);
    UniqueFd fd(::socket(addresses[i].family(), SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0));
    if (!fd) {
      last_error = errno;
      continue;
    }
    last_error = detail::connect_until(fd.get(), addresses[i], now + share);
    if (last_error == 0) {
      detail::set_blocking(fd.get());
      return fd;
    }
  }
  errno = last_error;
  throw_errno("connect to " + host + ':' + std::to_string(port));
}

// If the peer loses power or its cable, no packet tells us: the connection is "half-open" and a
// reader waits for ever. With keepalive the kernel sends a probe after idle_s seconds of silence
// and repeats it every interval_s seconds. After `count` probes without an answer, reads and
// writes fail with ETIMEDOUT. With the default values that takes about a minute.
inline void enable_keepalive(int fd, int idle_s = 30, int interval_s = 10, int count = 3) {
  const auto set = [fd](int level, int option, int value, const char* name) {
    if (::setsockopt(fd, level, option, &value, sizeof value) < 0) throw_errno(name);
  };
  set(IPPROTO_TCP, TCP_KEEPIDLE, idle_s, "TCP_KEEPIDLE");
  set(IPPROTO_TCP, TCP_KEEPINTVL, interval_s, "TCP_KEEPINTVL");
  set(IPPROTO_TCP, TCP_KEEPCNT, count, "TCP_KEEPCNT");
  set(SOL_SOCKET, SO_KEEPALIVE, 1, "SO_KEEPALIVE");
}

}  // namespace nk
