// Opens a door at the address you name, and tells how each visitor got in. Ctrl-C ends it.
//   who_can_knock ADDRESS PORT          for example: who_can_knock 0.0.0.0 5050
#include <sys/socket.h>

#include <cstdint>
#include <exception>
#include <iostream>
#include <string>

#include "door.hpp"   // for parse_number
#include "nk/address.hpp"
#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/tcp.hpp"

// open_door with an address of any family, made by resolve() from module 07.
nk::UniqueFd open_at(const nk::SocketAddress& address) {
  const std::string what = "bind " + address.to_string();   // before the call: it may change errno
  nk::UniqueFd fd(::socket(address.family(), SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!fd) nk::throw_errno("socket");
  const int on = 1;   // lesson 9
  if (::setsockopt(fd.get(), SOL_SOCKET, SO_REUSEADDR, &on, sizeof on) != 0) {
    nk::throw_errno("SO_REUSEADDR");
  }
  if (::bind(fd.get(), address.data(), address.length) != 0) nk::throw_errno(what);
  if (::listen(fd.get(), 64) != 0) nk::throw_errno("listen");
  return fd;
}

int main(int argc, char** argv) {
  if (argc != 3) {
    std::cerr << "usage: who_can_knock ADDRESS PORT\n";
    return 2;
  }
  try {
    const auto port = static_cast<std::uint16_t>(parse_number(argv[2], 0, 65535));
    const nk::SocketAddress address = nk::resolve(argv[1], port, SOCK_STREAM).front();
    const nk::UniqueFd door = open_at(address);
    std::cout << "open at " << address.to_string() << std::endl;

    while (true) {
      nk::SocketAddress peer;
      peer.length = sizeof peer.storage;
      const nk::UniqueFd visitor(::accept4(door.get(), reinterpret_cast<sockaddr*>(&peer.storage),
                                           &peer.length, SOCK_CLOEXEC));
      if (!visitor) nk::throw_errno("accept");

      // Our side of THIS conversation: the address that the visitor has dialled.
      nk::SocketAddress ours;
      ours.length = sizeof ours.storage;
      if (::getsockname(visitor.get(), reinterpret_cast<sockaddr*>(&ours.storage), &ours.length) != 0) {
        nk::throw_errno("getsockname");
      }
      std::cout << peer.to_string() << " has dialled " << ours.to_string() << std::endl;
      nk::send_all(visitor.get(), nk::as_bytes("I see you as " + peer.to_string() + "\n"));
    }
  } catch (const std::exception& problem) {
    std::cerr << "who_can_knock: " << problem.what() << "\n";
    return 1;
  }
}
