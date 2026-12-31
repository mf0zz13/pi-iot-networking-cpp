// Sends everything back, to one visitor after the other. What does a rude visitor do to it?
//   whose_problem PORT fragile|sturdy
#include <sys/socket.h>

#include <array>
#include <cerrno>
#include <exception>
#include <iostream>
#include <span>
#include <string>

#include "door.hpp"
#include "nk/tcp.hpp"

// Returns when the visitor hangs up. Throws if the conversation breaks.
void echo(int fd) {
  std::array<std::uint8_t, 512> buffer;
  while (const std::size_t count = nk::recv_some(fd, buffer)) {
    nk::send_all(fd, std::span(buffer).first(count));
  }
}

nk::UniqueFd next_visitor(int door) {
  while (true) {
    nk::UniqueFd visitor(::accept4(door, nullptr, nullptr, SOCK_CLOEXEC));   // who it is, nobody asks
    if (visitor) return visitor;
    // Neither of these two says anything about the door. All others we treat as our own problem.
    if (errno != EINTR && errno != ECONNABORTED) nk::throw_errno("accept");
  }
}

int main(int argc, char** argv) {
  const std::string mode = argc == 3 ? argv[2] : "";
  if (mode != "fragile" && mode != "sturdy") {
    std::cerr << "usage: whose_problem PORT fragile|sturdy\n";
    return 2;
  }
  try {
    const nk::UniqueFd door = open_door("127.0.0.1", argv[1]);
    std::cout << "open" << std::endl;
    for (int number = 1;; ++number) {
      const nk::UniqueFd visitor = next_visitor(door.get());   // outside the inner try
      if (mode == "fragile") {
        echo(visitor.get());
      } else {
        try {
          echo(visitor.get());
        } catch (const std::exception& problem) {   // the visitor's problem: this visit is over
          std::cout << "visitor " << number << " dropped: " << problem.what() << std::endl;
          continue;
        }
      }
      std::cout << "visitor " << number << " has finished" << std::endl;
    }
  } catch (const std::exception& problem) {   // our own problem: the server is over
    std::cerr << "whose_problem: " << problem.what() << "\n";
    return 1;
  }
}
