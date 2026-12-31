// Greets three visitors, one after the other, and shows which descriptor does what.
//   visitor_book PORT          for example: visitor_book 5050
#include <sys/socket.h>

#include <exception>
#include <iostream>
#include <string>

#include "door.hpp"
#include "nk/address.hpp"
#include "nk/bytes.hpp"
#include "nk/tcp.hpp"

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: visitor_book PORT\n";
    return 2;
  }
  try {
    const nk::UniqueFd door = open_door("127.0.0.1", argv[1]);
    std::cout << "the door is descriptor " << door.get() << std::endl;

    for (int number = 1; number <= 3; ++number) {
      nk::SocketAddress peer;
      peer.length = sizeof peer.storage;   // before EVERY call: this much room there is
      const nk::UniqueFd visitor(::accept4(door.get(), reinterpret_cast<sockaddr*>(&peer.storage),
                                           &peer.length, SOCK_CLOEXEC));
      if (!visitor) nk::throw_errno("accept");

      const std::string who = "visitor " + std::to_string(number) + ", calling from " + peer.to_string();
      std::cout << who << ", descriptor " << visitor.get() << std::endl;
      nk::send_all(visitor.get(), nk::as_bytes("You are " + who + "\n"));
    }  // visitor closes its conversation here. The door stays open
  } catch (const std::exception& problem) {
    std::cerr << "visitor_book: " << problem.what() << "\n";
    return 1;
  }
}
