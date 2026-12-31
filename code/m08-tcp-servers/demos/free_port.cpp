// Lets the kernel choose the ports, and asks which ones it has chosen.
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include <exception>
#include <iostream>

#include "nk/address.hpp"
#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

nk::UniqueFd new_socket() {
  nk::UniqueFd fd(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!fd) nk::throw_errno("socket");
  return fd;
}

// The address and the port on our side of a socket.
nk::SocketAddress own_address(int fd) {
  nk::SocketAddress address;
  address.length = sizeof address.storage;   // in: the room there is. out: the room in use
  if (::getsockname(fd, reinterpret_cast<sockaddr*>(&address.storage), &address.length) != 0) {
    nk::throw_errno("getsockname");
  }
  return address;
}

nk::UniqueFd open_any_door() {
  nk::UniqueFd fd = new_socket();
  sockaddr_in mine{};
  mine.sin_family = AF_INET;
  mine.sin_port = htons(0);   // 0 = "kernel, you choose"
  mine.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (::bind(fd.get(), reinterpret_cast<const sockaddr*>(&mine), sizeof mine) != 0) {
    nk::throw_errno("bind to any port");
  }
  if (::listen(fd.get(), 64) != 0) nk::throw_errno("listen");
  return fd;
}

int main() {
  try {
    const nk::UniqueFd first = open_any_door();
    const nk::UniqueFd second = open_any_door();
    const nk::SocketAddress door = own_address(first.get());
    std::cout << "first door:               " << door.to_string() << "\n";
    std::cout << "second door:              " << own_address(second.get()).to_string() << "\n";

    const nk::UniqueFd caller = new_socket();
    std::cout << "caller, before connect:   " << own_address(caller.get()).to_string() << "\n";
    if (::connect(caller.get(), door.data(), door.length) != 0) nk::throw_errno("connect");
    std::cout << "caller, after connect:    " << own_address(caller.get()).to_string() << "\n";

    const nk::UniqueFd careless = new_socket();
    if (::listen(careless.get(), 64) != 0) nk::throw_errno("listen");   // and no bind before it
    std::cout << "listen without bind:      " << own_address(careless.get()).to_string() << "\n";
  } catch (const std::exception& problem) {
    std::cerr << "free_port: " << problem.what() << "\n";
    return 1;
  }
}
