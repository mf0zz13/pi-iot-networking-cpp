// Two UDP sockets want the same port. SO_REUSEADDR decides between an error and a silent loss.
#include <poll.h>
#include <sys/socket.h>

#include <cstdint>
#include <iostream>

#include "nk/address.hpp"
#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/tcp_server.hpp"   // local_port
#include "nk/unique_fd.hpp"

nk::UniqueFd bind_to(std::uint16_t port, bool reuse) {
  nk::UniqueFd fd(::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0));
  if (!fd) nk::throw_errno("socket");
  const int on = 1;
  if (reuse && ::setsockopt(fd.get(), SOL_SOCKET, SO_REUSEADDR, &on, sizeof on) < 0) {
    nk::throw_errno("SO_REUSEADDR");
  }
  const nk::SocketAddress own = nk::resolve("127.0.0.1", port, SOCK_DGRAM).front();
  if (::bind(fd.get(), own.data(), own.length) < 0) nk::throw_errno("bind");
  return fd;
}

// Takes everything that is waiting, and counts it.
int count_datagrams(int fd) {
  int count = 0;
  pollfd waiter{fd, POLLIN, 0};
  while (::poll(&waiter, 1, 0) > 0) {   // 0: only look, do not wait
    std::uint8_t buffer[64];
    if (::recvfrom(fd, buffer, sizeof buffer, 0, nullptr, nullptr) < 0) nk::throw_errno("recvfrom");
    ++count;
  }
  return count;
}

void try_it(bool reuse) {
  std::cout << (reuse ? "with" : "without") << " SO_REUSEADDR\n";
  try {
    const nk::UniqueFd first = bind_to(0, reuse);
    const std::uint16_t port = nk::local_port(first.get());
    const nk::UniqueFd second = bind_to(port, reuse);
    std::cout << "  the second bind works, too\n";

    const nk::UniqueFd sender(::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0));
    if (!sender) nk::throw_errno("socket");
    const nk::SocketAddress to = nk::resolve("127.0.0.1", port, SOCK_DGRAM).front();
    for (int i = 0; i < 10; ++i) {
      if (::sendto(sender.get(), "hello", 5, 0, to.data(), to.length) < 0) nk::throw_errno("sendto");
    }
    std::cout << "  10 datagrams sent. first: " << count_datagrams(first.get())
              << ", second: " << count_datagrams(second.get()) << "\n";
  } catch (const std::system_error& problem) {
    std::cout << "  " << problem.what() << "\n";
  }
}

int main() {
  try_it(false);
  try_it(true);
}
