// A port that does not answer, for practising. It behaves like a machine that has vanished,
// but nothing leaves this computer.
//
// The trick: a listening socket keeps finished connections in a queue until accept() takes them
// out. This one has room for one connection, and nobody ever calls accept(). When the queue is
// full, Linux ignores further attempts. It does not even refuse them.
#include <sys/socket.h>

#include <iostream>
#include <string>
#include <vector>

#include "nk/address.hpp"
#include "nk/error.hpp"
#include "nk/tcp_server.hpp"
#include "nk/unique_fd.hpp"

int main() {
  const nk::UniqueFd listener = nk::tcp_listen(0, "127.0.0.1", 0);
  const std::uint16_t port = nk::local_port(listener.get());
  const nk::SocketAddress self = nk::resolve("127.0.0.1", port, SOCK_STREAM).front();

  std::vector<nk::UniqueFd> queue;
  for (int i = 0; i < 4; ++i) {   // more than enough to fill it
    queue.emplace_back(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0));
    if (!queue.back()) nk::throw_errno("socket");
    if (::connect(queue.back().get(), self.data(), self.length) < 0 && errno != EINPROGRESS) {
      nk::throw_errno("connect");
    }
  }
  std::cout << "port " << port << " is silent now. Press Enter to end." << std::endl;
  std::string line;
  std::getline(std::cin, line);
}
