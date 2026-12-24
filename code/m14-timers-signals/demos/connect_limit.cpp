// Tries to connect, but not for longer than you allow.
//   connect_limit HOST PORT LIMIT_MS
#include <poll.h>
#include <sys/socket.h>

#include <cerrno>
#include <chrono>
#include <cstring>
#include <iostream>
#include <string>

#include "nk/address.hpp"
#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

// Returns 0 when connected, otherwise the errno value that says why not.
int connect_within(int fd, const nk::SocketAddress& address, int limit_ms) {
  if (::connect(fd, address.data(), address.length) == 0) return 0;
  if (errno != EINPROGRESS) return errno;   // failed at once
  std::cout << "connect() came back at once: " << std::strerror(errno) << "\n";

  pollfd waiter{fd, POLLOUT, 0};
  const int count = ::poll(&waiter, 1, limit_ms);
  if (count < 0) return errno;
  if (count == 0) return ETIMEDOUT;   // no answer yet, and we do not want to wait longer

  int result = 0;   // the attempt is over: ask how it ended
  socklen_t size = sizeof result;
  if (::getsockopt(fd, SOL_SOCKET, SO_ERROR, &result, &size) < 0) return errno;
  return result;
}

int main(int argc, char** argv) {
  if (argc != 4) {
    std::cerr << "usage: connect_limit HOST PORT LIMIT_MS\n";
    return 2;
  }
  try {
    const auto port = static_cast<std::uint16_t>(std::stoi(argv[2]));
    const nk::SocketAddress address = nk::resolve(argv[1], port, SOCK_STREAM).front();
    const nk::UniqueFd fd(
        ::socket(address.family(), SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0));
    if (!fd) nk::throw_errno("socket");

    const auto start = std::chrono::steady_clock::now();
    const int error = connect_within(fd.get(), address, std::stoi(argv[3]));
    const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start);
    std::cout << address.to_string() << ": " << (error == 0 ? "connected" : std::strerror(error))
              << " after " << took.count() << " ms\n";
    return error == 0 ? 0 : 1;
  } catch (const std::exception& problem) {
    std::cerr << problem.what() << "\n";
    return 1;
  }
}
