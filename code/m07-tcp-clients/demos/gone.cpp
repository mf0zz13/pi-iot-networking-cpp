// Sends one line per second. Stop the other side, and see what a send into nothing does.
//   gone IP PORT signal|error
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include <chrono>
#include <iostream>
#include <string>
#include <thread>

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

int main(int argc, char** argv) {
  if (argc != 4) {
    std::cerr << "usage: gone IP PORT signal|error\n";
    return 2;
  }
  const int flags = std::string(argv[3]) == "error" ? MSG_NOSIGNAL : 0;
  try {
    const nk::UniqueFd fd = connect_to(argv[1], std::stoi(argv[2]));
    for (int i = 1; i <= 30; ++i) {
      const std::string line = "line " + std::to_string(i) + "\n";
      if (::send(fd.get(), line.data(), line.size(), flags) < 0) nk::throw_errno("send");
      std::cout << "sent line " << i << std::endl;  // endl: show it at once
      std::this_thread::sleep_for(std::chrono::seconds(1));
    }
  } catch (const std::exception& problem) {
    std::cout << problem.what() << "\n";
    std::cout << "still alive, so we can clean up and try again later\n";
    return 1;
  }
}
