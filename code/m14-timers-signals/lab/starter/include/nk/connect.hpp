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
#include <stdexcept>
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
    // TODO 6: poll fd for `events`, at most wait_ms milliseconds, and look at the result:
    //         more than 0: return true. Less than 0: go round again for EINTR, throw_errno for
    //         anything else. 0: return false if the deadline has passed, else go round again.
    throw std::logic_error("TODO 6: wait_ready, descriptor " + std::to_string(fd) + ", events " +
                           std::to_string(events) + ", " + std::to_string(wait_ms) + " ms left");
  }
}

inline void set_blocking(int fd) {
  const int flags = ::fcntl(fd, F_GETFL);
  if (flags < 0 || ::fcntl(fd, F_SETFL, flags & ~O_NONBLOCK) < 0) throw_errno("fcntl");
}

// Returns 0 if the non-blocking socket got connected before the deadline, otherwise an errno.
inline int connect_until(int fd, const SocketAddress& address, Clock::time_point deadline) {
  // TODO 7: start connect(). EINPROGRESS and EINTR both mean that the kernel works on it in the
  //         background; any other failure is the result. Then wait with wait_ready() until the
  //         socket is writable (too late: ETIMEDOUT), and ask SO_ERROR how the attempt ended.
  throw std::logic_error("TODO 7: connect_until, descriptor " + std::to_string(fd) + " to " + address.to_string() +
                         (deadline > Clock::now() ? "" : ", too late"));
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
    // TODO 8: a) share = the time left until the deadline / the number of addresses not tried yet.
    //         b) Create a socket of this address's family: SOCK_STREAM, SOCK_CLOEXEC and
    //            SOCK_NONBLOCK. If that fails, remember errno in last_error and try the next one.
    //         c) connect_until(), with now + share as its deadline. Keep the answer in last_error.
    //         d) If it is 0, make the socket blocking again with detail::set_blocking() and
    //            return it.
    throw std::logic_error("TODO 8: tcp_connect_timeout to " + addresses[i].to_string() +
                           (deadline > detail::Clock::now() ? "" : ", too late"));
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
  // TODO 9: four calls of set(): the three numbers on level IPPROTO_TCP, and SO_KEEPALIVE = 1 on
  //         level SOL_SOCKET, which switches keepalive on. The last argument is the option's name.
  static_cast<void>(set);   // delete this line and the next one
  throw std::logic_error("TODO 9: enable_keepalive " + std::to_string(idle_s) + "/" +
                         std::to_string(interval_s) + "/" + std::to_string(count));
}

}  // namespace nk
