// Claims a port, and opens it for visitors one step later. Knock after each step.
//   claim_port PORT            for example: claim_port 5050
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include <cstdint>
#include <exception>
#include <iostream>
#include <string>

#include "door.hpp"   // for parse_number
#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

void wait_for_enter() {
  std::cout << "  (press Enter)" << std::flush;
  std::cin.get();
}

void claim_and_open(const std::string& port) {
  // Our own address this time, and not the address of somebody we want to call.
  sockaddr_in mine{};
  mine.sin_family = AF_INET;
  mine.sin_port = htons(static_cast<std::uint16_t>(parse_number(port, 1, 65535)));
  mine.sin_addr.s_addr = htonl(INADDR_LOOPBACK);   // 127.0.0.1

  const nk::UniqueFd fd(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!fd) nk::throw_errno("socket");

  const std::string what = "bind 127.0.0.1:" + port;   // before the call: it may change errno
  if (::bind(fd.get(), reinterpret_cast<const sockaddr*>(&mine), sizeof mine) != 0) {
    nk::throw_errno(what);
  }
  std::cout << "port " << port << " is ours, the door is shut";
  wait_for_enter();

  if (::listen(fd.get(), 64) != 0) nk::throw_errno("listen");
  std::cout << "the door is open";
  wait_for_enter();
}  // fd closes the socket here, and the port is free again

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: claim_port PORT\n";
    return 2;
  }
  try {
    claim_and_open(argv[1]);
  } catch (const std::exception& problem) {
    std::cerr << "claim_port: " << problem.what() << "\n";
    return 1;
  }
}
