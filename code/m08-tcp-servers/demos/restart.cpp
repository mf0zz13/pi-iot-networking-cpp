// A server hangs up on its visitor and stops. Can the next one have the port at once?
// Tries it with SO_REUSEADDR in neither server, in one of them, and in both.
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include <cerrno>
#include <cstdint>
#include <cstring>
#include <exception>
#include <iostream>
#include <string>

#include "nk/address.hpp"
#include "nk/tcp.hpp"

struct Attempt {
  nk::UniqueFd door;
  int error = 0;   // 0, or the errno value of the bind that failed
};

Attempt start_server(std::uint16_t port, bool reuse) {
  sockaddr_in mine{};
  mine.sin_family = AF_INET;
  mine.sin_port = htons(port);
  mine.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  nk::UniqueFd fd(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!fd) nk::throw_errno("socket");
  const int on = reuse ? 1 : 0;
  if (::setsockopt(fd.get(), SOL_SOCKET, SO_REUSEADDR, &on, sizeof on) != 0) {
    nk::throw_errno("SO_REUSEADDR");
  }
  Attempt attempt;
  if (::bind(fd.get(), reinterpret_cast<const sockaddr*>(&mine), sizeof mine) != 0) {
    attempt.error = errno;
    return attempt;
  }
  if (::listen(fd.get(), 64) != 0) nk::throw_errno("listen");
  attempt.door = std::move(fd);
  return attempt;
}

std::uint16_t port_of(int fd) {
  nk::SocketAddress address;
  address.length = sizeof address.storage;
  if (::getsockname(fd, reinterpret_cast<sockaddr*>(&address.storage), &address.length) != 0) {
    nk::throw_errno("getsockname");
  }
  return address.port();
}

std::string result(const Attempt& attempt) {
  return attempt.error == 0 ? "ok" : std::strerror(attempt.error);
}

void play(const std::string& title, bool old_reuses, bool new_reuses) {
  Attempt old_server = start_server(0, old_reuses);
  if (old_server.error != 0) throw std::runtime_error("no free port");
  const std::uint16_t port = port_of(old_server.door.get());
  {
    nk::UniqueFd visitor = nk::tcp_connect("127.0.0.1", port);
    nk::UniqueFd conversation(::accept4(old_server.door.get(), nullptr, nullptr, SOCK_CLOEXEC));
    if (!conversation) nk::throw_errno("accept");
    conversation.reset();   // the server hangs up first ...
    visitor.reset();
  }
  old_server.door.reset();   // ... and stops
  const Attempt new_server = start_server(port, new_reuses);
  std::cout << title << result(new_server) << "\n";
  if (new_server.error == 0) {
    std::cout << "a second one beside it:   " << result(start_server(port, new_reuses)) << "\n";
  }
}

int main() {
  try {
    play("option in neither:        ", false, false);
    play("only in the new server:   ", false, true);
    play("only in the old server:   ", true, false);
    play("in both:                  ", true, true);
  } catch (const std::exception& problem) {
    std::cerr << "restart: " << problem.what() << "\n";
    return 1;
  }
}
