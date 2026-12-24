// The smallest TCP client: connect to one numeric address, say hello, hang up.
//   hello_tcp IP PORT          for example: hello_tcp 127.0.0.1 5000
#include <arpa/inet.h>   // htons(), htonl()
#include <netinet/in.h>  // sockaddr_in
#include <sys/socket.h>  // socket(), connect(), send()

#include <iostream>
#include <string>

#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/ipv4.hpp"
#include "nk/unique_fd.hpp"

void say_hello(nk::Ipv4Addr ip, std::uint16_t port) {
  // 1. Ask the kernel for a socket. It is a file descriptor, so UniqueFd can own it.
  const nk::UniqueFd fd(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!fd) nk::throw_errno("socket");
  std::cout << "socket() gave us descriptor " << fd.get() << "\n";

  // 2. Write down who to call, in the form the kernel expects.
  sockaddr_in peer{};
  peer.sin_family = AF_INET;
  peer.sin_port = htons(port);
  peer.sin_addr.s_addr = htonl(ip.value);
  std::cout << "the address as bytes:\n"
            << nk::hexdump({reinterpret_cast<const std::uint8_t*>(&peer), sizeof peer});

  // 3. Call. This waits until the other side answers or refuses.
  if (::connect(fd.get(), reinterpret_cast<const sockaddr*>(&peer), sizeof peer) != 0) {
    nk::throw_errno("connect to " + ip.to_string() + ":" + std::to_string(port));
  }
  std::cout << "connected\n";

  // 4. Talk.
  const std::string greeting = "hello from the Pi\n";
  const ssize_t sent = ::send(fd.get(), greeting.data(), greeting.size(), 0);
  if (sent < 0) nk::throw_errno("send");
  std::cout << "sent " << sent << " bytes\n";
}  // 5. UniqueFd closes the descriptor here, and that ends the connection.

int main(int argc, char** argv) {
  const auto ip = argc == 3 ? nk::Ipv4Addr::parse(argv[1]) : std::nullopt;
  if (!ip) {
    std::cerr << "usage: hello_tcp IP PORT\n";
    return 2;
  }
  try {
    say_hello(*ip, static_cast<std::uint16_t>(std::stoi(argv[2])));
  } catch (const std::exception& problem) {
    std::cerr << problem.what() << "\n";
    return 1;
  }
}
