// Waits for data, but not for ever.
//   patience IP PORT TIMEOUT_MS          for example: patience 127.0.0.1 5000 1500
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>  // timeval

#include <cerrno>
#include <chrono>
#include <cstring>
#include <iostream>
#include <string>

#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/ipv4.hpp"
#include "nk/unique_fd.hpp"

nk::UniqueFd connect_to(const std::string& ip, int port) {  // as in lesson 3
  sockaddr_in peer{};
  peer.sin_family = AF_INET;
  peer.sin_port = htons(static_cast<std::uint16_t>(port));
  peer.sin_addr.s_addr = htonl(nk::Ipv4Addr::parse(ip).value().value);
  nk::UniqueFd fd(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!fd) nk::throw_errno("socket");
  if (::connect(fd.get(), reinterpret_cast<const sockaddr*>(&peer), sizeof peer) != 0) {
    nk::throw_errno("connect");
  }
  return fd;
}

void limit_waiting(int fd, std::chrono::milliseconds limit) {
  timeval tv{};
  tv.tv_sec = limit.count() / 1000;            // whole seconds
  tv.tv_usec = limit.count() % 1000 * 1000;    // the rest, in MICROseconds
  if (::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv) != 0) nk::throw_errno("setsockopt");
}

int main(int argc, char** argv) {
  if (argc != 4) {
    std::cerr << "usage: patience IP PORT TIMEOUT_MS\n";
    return 2;
  }
  try {
    const nk::UniqueFd fd = connect_to(argv[1], std::stoi(argv[2]));
    limit_waiting(fd.get(), std::chrono::milliseconds(std::stoi(argv[3])));

    nk::Bytes buffer(1024);
    for (int silences = 0; silences < 3;) {
      const auto start = std::chrono::steady_clock::now();
      const ssize_t received = ::recv(fd.get(), buffer.data(), buffer.size(), 0);
      const int error = errno;  // save it before anything else can change it
      const auto waited = std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::steady_clock::now() - start);
      std::cout << "after " << waited.count() << " ms: ";

      if (received > 0) {
        std::cout << received << " bytes\n";
        silences = 0;
      } else if (received == 0) {
        std::cout << "the other side has finished\n";
        return 0;
      } else if (error == EAGAIN) {
        ++silences;
        std::cout << "nothing (" << std::strerror(error) << ")\n";
      } else if (error == EINTR) {
        std::cout << "interrupted by a signal, asking again\n";
      } else {
        errno = error;
        nk::throw_errno("recv");
      }
    }
    std::cout << "three silences in a row: giving up\n";
    return 1;
  } catch (const std::exception& problem) {
    std::cerr << problem.what() << "\n";
    return 1;
  }
}
