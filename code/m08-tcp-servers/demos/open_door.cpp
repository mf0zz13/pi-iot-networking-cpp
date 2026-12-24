// Claims a port and lets clients queue up, but never answers them.
//   open_door [port] [backlog]
#include <netinet/in.h>
#include <sys/socket.h>

#include <cstdint>
#include <iostream>
#include <string>

#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

int main(int argc, char** argv) {
  try {
    const int port = argc > 1 ? std::stoi(argv[1]) : 0;   // 0 = "kernel, you choose"
    const int backlog = argc > 2 ? std::stoi(argv[2]) : 64;

    const nk::UniqueFd listener(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
    if (!listener) nk::throw_errno("socket");

    // Our own address this time, not the address of somebody we want to call.
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(static_cast<std::uint16_t>(port));
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);   // 127.0.0.1
    if (::bind(listener.get(), reinterpret_cast<const sockaddr*>(&address), sizeof address) < 0) {
      nk::throw_errno("bind");
    }
    if (::listen(listener.get(), backlog) < 0) nk::throw_errno("listen");

    // Ask which port we really got.
    sockaddr_in actual{};
    socklen_t length = sizeof actual;
    if (::getsockname(listener.get(), reinterpret_cast<sockaddr*>(&actual), &length) < 0) {
      nk::throw_errno("getsockname");
    }
    std::cout << "asked for port " << port << ", got port " << ntohs(actual.sin_port) << "\n"
              << "listening; press Enter to stop" << std::endl;
    std::cin.get();
  } catch (const std::exception& problem) {
    std::cerr << "open_door: " << problem.what() << "\n";
    return 1;
  }
}
