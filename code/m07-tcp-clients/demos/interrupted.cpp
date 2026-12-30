// Calls an address, and finishes the call although a signal has interrupted it.
//   interrupted IP PORT        press Ctrl-Z while it waits, then type fg
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>

#include <cerrno>
#include <chrono>
#include <cstring>
#include <exception>
#include <iostream>

#include "call.hpp"

using Clock = std::chrono::steady_clock;

// The kernel goes on connecting after EINTR. Waits for the end, and returns 0 or the errno value.
int finish_connect(int fd) {
  pollfd waiter{fd, POLLOUT, 0};   // "tell me when I can write": then the attempt is over
  while (::poll(&waiter, 1, -1) < 0) {
    if (errno != EINTR) return errno;
  }
  int result = 0;
  socklen_t length = sizeof result;
  if (::getsockopt(fd, SOL_SOCKET, SO_ERROR, &result, &length) != 0) return errno;
  return result;
}

int main(int argc, char** argv) {
  const auto ip = argc == 3 ? nk::Ipv4Addr::parse(argv[1]) : std::nullopt;
  if (!ip) {
    std::cerr << "usage: interrupted IP PORT\n";
    return 2;
  }
  try {
    sockaddr_in peer{};
    peer.sin_family = AF_INET;
    peer.sin_port = htons(static_cast<std::uint16_t>(parse_number(argv[2], 1, 65535)));
    peer.sin_addr.s_addr = htonl(ip->value);

    const nk::UniqueFd fd(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
    if (!fd) nk::throw_errno("socket");
    const timeval half_a_minute{30, 0};   // only with a time limit does Ctrl-Z interrupt a connect
    if (::setsockopt(fd.get(), SOL_SOCKET, SO_SNDTIMEO, &half_a_minute, sizeof half_a_minute) != 0) {
      nk::throw_errno("SO_SNDTIMEO");
    }

    const auto start = Clock::now();
    int error = ::connect(fd.get(), reinterpret_cast<const sockaddr*>(&peer), sizeof peer) == 0 ? 0 : errno;
    if (error == EINTR) {
      std::cout << "connect: " << std::strerror(error) << std::endl;
      error = finish_connect(fd.get());
    }
    const auto waited = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start);
    std::cout << "after " << waited.count() << " ms: " << (error == 0 ? "connected" : std::strerror(error)) << "\n";
    return error == 0 ? 0 : 1;
  } catch (const std::exception& problem) {
    std::cerr << "interrupted: " << problem.what() << "\n";
    return 1;
  }
}
