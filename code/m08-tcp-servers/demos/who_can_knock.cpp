// Listens on the address you name, waits for one visitor, and tells how they got in.
//   who_can_knock ADDRESS PORT
#include <sys/socket.h>

#include <cstdint>
#include <iostream>
#include <string>

#include "nk/address.hpp"
#include "nk/error.hpp"
#include "nk/tcp.hpp"
#include "nk/unique_fd.hpp"

int main(int argc, char** argv) {
  if (argc != 3) {
    std::cerr << "usage: who_can_knock ADDRESS PORT\n";
    return 2;
  }
  try {
    const auto port = static_cast<std::uint16_t>(std::stoi(argv[2]));
    // resolve() from module 07 also turns text such as "0.0.0.0" into a socket address.
    const nk::SocketAddress address = nk::resolve(argv[1], port, SOCK_STREAM).front();

    const nk::UniqueFd listener(::socket(address.family(), SOCK_STREAM | SOCK_CLOEXEC, 0));
    if (!listener) nk::throw_errno("socket");
    if (::bind(listener.get(), address.data(), address.length) < 0) {
      nk::throw_errno("bind " + address.to_string());
    }
    if (::listen(listener.get(), 64) < 0) nk::throw_errno("listen");
    std::cout << "listening on " << address.to_string() << std::endl;

    nk::SocketAddress peer;
    peer.length = sizeof peer.storage;
    const nk::UniqueFd client(::accept4(listener.get(), reinterpret_cast<sockaddr*>(&peer.storage),
                                        &peer.length, SOCK_CLOEXEC));
    if (!client) nk::throw_errno("accept");

    // The listener may be bound to "every address", but a conversation always has exactly one
    // address on our side: the one that this visitor dialled.
    nk::SocketAddress ours;
    ours.length = sizeof ours.storage;
    if (::getsockname(client.get(), reinterpret_cast<sockaddr*>(&ours.storage), &ours.length) < 0) {
      nk::throw_errno("getsockname");
    }
    std::cout << "visitor " << peer.to_string() << " dialled " << ours.to_string() << "\n";
    nk::send_all(client.get(), nk::as_bytes("You got in through " + ours.to_string() + "\n"));
  } catch (const std::exception& problem) {
    std::cerr << "who_can_knock: " << problem.what() << "\n";
    return 1;
  }
}
