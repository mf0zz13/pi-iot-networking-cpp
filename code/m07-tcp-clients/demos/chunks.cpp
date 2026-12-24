// Prints exactly what each recv() returns. This is the experiment program of the module.
//   chunks IP PORT [WAIT_MS] [BUFFER_SIZE]
// WAIT_MS: sleep this long after connecting, before the first recv (default 0).
// BUFFER_SIZE: the most that one recv may return (default 4096).
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include <chrono>
#include <iostream>
#include <string>
#include <thread>  // only for std::this_thread::sleep_for

#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/ipv4.hpp"
#include "nk/unique_fd.hpp"

// Lesson 1, packed into a function.
nk::UniqueFd connect_to(const std::string& ip, int port) {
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

void show_every_recv(int fd, std::size_t buffer_size) {
  nk::Bytes buffer(buffer_size);
  std::size_t total = 0;
  for (int number = 1;; ++number) {
    const ssize_t received = ::recv(fd, buffer.data(), buffer.size(), 0);
    if (received < 0) nk::throw_errno("recv");
    if (received == 0) {
      std::cout << "recv #" << number << ": 0 bytes, the other side has finished\n";
      std::cout << "total: " << total << " bytes\n";
      return;
    }
    const auto count = static_cast<std::size_t>(received);
    total += count;
    std::cout << "recv #" << number << ": " << count << " bytes\n";
    // Only the first `count` bytes are new. The rest of the buffer is old or empty.
    if (count <= 32) std::cout << nk::hexdump(nk::ByteView(buffer).first(count));
  }
}

int main(int argc, char** argv) {
  if (argc < 3) {
    std::cerr << "usage: chunks IP PORT [WAIT_MS] [BUFFER_SIZE]\n";
    return 2;
  }
  try {
    const int wait_ms = argc > 3 ? std::stoi(argv[3]) : 0;
    const std::size_t buffer_size = argc > 4 ? std::stoul(argv[4]) : 4096;
    const nk::UniqueFd fd = connect_to(argv[1], std::stoi(argv[2]));
    std::this_thread::sleep_for(std::chrono::milliseconds(wait_ms));
    show_every_recv(fd.get(), buffer_size);
  } catch (const std::exception& problem) {
    std::cerr << problem.what() << "\n";
    return 1;
  }
}
