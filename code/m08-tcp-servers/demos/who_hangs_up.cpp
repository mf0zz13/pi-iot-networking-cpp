// Plays one short visit. Then the server stops, and a new one wants the same port.
//   who_hangs_up PORT server|visitor          who hangs up first?
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include <cerrno>
#include <chrono>
#include <cstdint>
#include <exception>
#include <iomanip>
#include <iostream>
#include <string>
#include <thread>

#include "door.hpp"   // for parse_number
#include "nk/tcp.hpp"

// A door without any option. If the port is taken, the result is empty.
nk::UniqueFd plain_door(std::uint16_t port) {
  sockaddr_in mine{};
  mine.sin_family = AF_INET;
  mine.sin_port = htons(port);
  mine.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  nk::UniqueFd fd(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!fd) nk::throw_errno("socket");
  if (::bind(fd.get(), reinterpret_cast<const sockaddr*>(&mine), sizeof mine) != 0) {
    if (errno == EADDRINUSE) return nk::UniqueFd();
    nk::throw_errno("bind");
  }
  if (::listen(fd.get(), 64) != 0) nk::throw_errno("listen");
  return fd;
}

void one_visit(int door, std::uint16_t port, bool server_first) {
  nk::UniqueFd visitor = nk::tcp_connect("127.0.0.1", port);
  nk::UniqueFd conversation(::accept4(door, nullptr, nullptr, SOCK_CLOEXEC));
  if (!conversation) nk::throw_errno("accept");
  (server_first ? conversation : visitor).reset();
  std::this_thread::sleep_for(std::chrono::milliseconds(50));   // the goodbye arrives
  (server_first ? visitor : conversation).reset();
}

int main(int argc, char** argv) {
  const std::string first = argc == 3 ? argv[2] : "";
  if (first != "server" && first != "visitor") {
    std::cerr << "usage: who_hangs_up PORT server|visitor\n";
    return 2;
  }
  try {
    const auto port = static_cast<std::uint16_t>(parse_number(argv[1], 1, 65535));
    nk::UniqueFd door = plain_door(port);
    if (!door) {
      std::cout << "port " << port << " is still taken\n";
      return 1;
    }
    one_visit(door.get(), port, first == "server");
    door.reset();   // the server stops
    std::cout << "the " << first << " hung up first. Then the server stopped" << std::endl;

    const auto start = std::chrono::steady_clock::now();
    while (!(door = plain_door(port))) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    const std::chrono::duration<double> waited = std::chrono::steady_clock::now() - start;
    std::cout << "a new server got port " << port << " after " << std::fixed << std::setprecision(1)
              << waited.count() << " seconds\n";
  } catch (const std::exception& problem) {
    std::cerr << "who_hangs_up: " << problem.what() << "\n";
    return 1;
  }
}
