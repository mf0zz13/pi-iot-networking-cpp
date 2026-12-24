// An echo server that serves one client at a time. Green LED: free. Yellow LED: busy.
//   one_at_a_time [port] [idle-seconds]      0 idle seconds = wait for ever
#include <netinet/in.h>
#include <sys/socket.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <span>
#include <string>

#include "nk/address.hpp"
#include "nk/bench.hpp"
#include "nk/error.hpp"
#include "nk/tcp.hpp"
#include "nk/unique_fd.hpp"

nk::UniqueFd open_listener(std::uint16_t port) {
  nk::UniqueFd listener(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!listener) nk::throw_errno("socket");
  const int on = 1;
  if (::setsockopt(listener.get(), SOL_SOCKET, SO_REUSEADDR, &on, sizeof on) < 0) {
    nk::throw_errno("SO_REUSEADDR");
  }
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_port = htons(port);
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (::bind(listener.get(), reinterpret_cast<const sockaddr*>(&address), sizeof address) < 0) {
    nk::throw_errno("bind");
  }
  if (::listen(listener.get(), 64) < 0) nk::throw_errno("listen");
  return listener;
}

// Sends everything back until the client hangs up.
void echo(int fd) {
  std::array<std::uint8_t, 512> buffer;
  while (true) {
    const std::size_t count = nk::recv_some(fd, buffer);   // everybody else waits HERE
    if (count == 0) return;
    nk::send_all(fd, std::span(buffer).first(count));
  }
}

int main(int argc, char** argv) {
  try {
    const auto port = static_cast<std::uint16_t>(argc > 1 ? std::stoi(argv[1]) : 5050);
    const std::chrono::seconds idle(argc > 2 ? std::stoi(argv[2]) : 0);
    nk::Bench bench = nk::open_bench();
    const nk::UniqueFd listener = open_listener(port);
    std::cout << "echo server on 127.0.0.1:" << port << std::endl;

    while (true) {
      bench.yellow->set(false);
      bench.green->set(true);

      nk::SocketAddress peer;
      peer.length = sizeof peer.storage;
      const nk::UniqueFd client(::accept4(listener.get(),
                                          reinterpret_cast<sockaddr*>(&peer.storage),
                                          &peer.length, SOCK_CLOEXEC));
      if (!client) nk::throw_errno("accept");

      bench.green->set(false);
      bench.yellow->set(true);
      std::cout << "serving " << peer.to_string() << std::endl;
      try {
        nk::set_io_timeout(client.get(), idle);
        echo(client.get());
        std::cout << "  it hung up" << std::endl;
      } catch (const std::exception& problem) {   // one bad client must not stop the server
        std::cout << "  dropped: " << problem.what() << std::endl;
      }
    }
  } catch (const std::exception& problem) {
    std::cerr << "one_at_a_time: " << problem.what() << "\n";
    return 1;
  }
}
