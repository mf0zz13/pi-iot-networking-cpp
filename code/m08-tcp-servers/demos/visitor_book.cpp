// Greets three visitors, one after the other, and shows which descriptor does what.
//   visitor_book [port]
#include <netinet/in.h>
#include <sys/socket.h>

#include <cstdint>
#include <iostream>
#include <string>

#include "nk/address.hpp"
#include "nk/error.hpp"
#include "nk/tcp.hpp"
#include "nk/unique_fd.hpp"

int main(int argc, char** argv) {
  try {
    const int port = argc > 1 ? std::stoi(argv[1]) : 5050;

    const nk::UniqueFd listener(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
    if (!listener) nk::throw_errno("socket");
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(static_cast<std::uint16_t>(port));
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (::bind(listener.get(), reinterpret_cast<const sockaddr*>(&address), sizeof address) < 0) {
      nk::throw_errno("bind");
    }
    if (::listen(listener.get(), 64) < 0) nk::throw_errno("listen");
    std::cout << "listener is descriptor " << listener.get() << ", port " << port << std::endl;

    for (int visitor = 1; visitor <= 3; ++visitor) {
      nk::SocketAddress peer;
      peer.length = sizeof peer.storage;   // in: the space we offer. out: the space used
      const nk::UniqueFd client(::accept4(listener.get(),
                                          reinterpret_cast<sockaddr*>(&peer.storage),
                                          &peer.length, SOCK_CLOEXEC));
      if (!client) nk::throw_errno("accept");

      std::cout << "visitor " << visitor << " is descriptor " << client.get() << ", calling from "
                << peer.to_string() << std::endl;
      nk::send_all(client.get(), nk::as_bytes("You are visitor " + std::to_string(visitor) +
                                              ", calling from " + peer.to_string() + "\n"));
    }   // end of the loop body: client's destructor closes the conversation, not the listener
  } catch (const std::exception& problem) {
    std::cerr << "visitor_book: " << problem.what() << "\n";
    return 1;
  }
}
