// Sends everything back, to one visitor at a time. Green LED: free. Yellow LED: busy.
//   one_at_a_time PORT [IDLE_SECONDS]    without the second number it waits for ever
#include <sys/socket.h>

#include <array>
#include <cerrno>
#include <chrono>
#include <exception>
#include <iostream>
#include <span>

#include "door.hpp"
#include "nk/address.hpp"
#include "nk/bench.hpp"
#include "nk/tcp.hpp"

// Returns when the visitor hangs up.
void echo(int fd) {
  std::array<std::uint8_t, 512> buffer;
  while (const std::size_t count = nk::recv_some(fd, buffer)) {   // everybody else waits HERE
    nk::send_all(fd, std::span(buffer).first(count));
  }
}

int main(int argc, char** argv) {
  if (argc != 2 && argc != 3) {
    std::cerr << "usage: one_at_a_time PORT [IDLE_SECONDS]\n";
    return 2;
  }
  try {
    const std::chrono::seconds idle(argc == 3 ? parse_number(argv[2], 1, 3600) : 0);   // 0: no limit
    nk::Bench bench = nk::open_bench();
    const nk::UniqueFd door = open_door("127.0.0.1", argv[1]);
    std::cout << "open" << std::endl;

    while (true) {
      bench.yellow->set(false);
      bench.green->set(true);
      nk::SocketAddress peer;
      peer.length = sizeof peer.storage;
      const nk::UniqueFd visitor(::accept4(door.get(), reinterpret_cast<sockaddr*>(&peer.storage),
                                           &peer.length, SOCK_CLOEXEC));
      if (!visitor) {
        if (errno == EINTR || errno == ECONNABORTED) continue;   // lesson 7: not the door's fault
        nk::throw_errno("accept");
      }
      bench.green->set(false);
      bench.yellow->set(true);

      std::cout << "serving " << peer.to_string() << std::endl;
      try {
        nk::set_io_timeout(visitor.get(), idle);
        echo(visitor.get());
        std::cout << "  has finished" << std::endl;
      } catch (const std::exception& problem) {
        std::cout << "  dropped: " << problem.what() << std::endl;
      }
    }
  } catch (const std::exception& problem) {
    std::cerr << "one_at_a_time: " << problem.what() << "\n";
    return 1;
  }
}
