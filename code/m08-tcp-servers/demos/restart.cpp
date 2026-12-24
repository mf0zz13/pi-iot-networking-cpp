// Plays "server stops, server starts again" twice: without and with SO_REUSEADDR.
#include <netinet/in.h>
#include <sys/socket.h>

#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>

#include "nk/error.hpp"
#include "nk/tcp.hpp"
#include "nk/unique_fd.hpp"

// Tries to start a server. Returns 0, or the errno value that stopped it.
int start_server(nk::UniqueFd& listener, std::uint16_t port, bool reuse) {
  listener.reset(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!listener) return errno;
  const int on = 1;
  if (reuse && ::setsockopt(listener.get(), SOL_SOCKET, SO_REUSEADDR, &on, sizeof on) < 0) {
    return errno;
  }
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_port = htons(port);
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (::bind(listener.get(), reinterpret_cast<const sockaddr*>(&address), sizeof address) < 0) return errno;
  if (::listen(listener.get(), 64) < 0) return errno;
  return 0;
}

std::string result(int error) { return error == 0 ? "ok" : std::strerror(error); }

void play(std::uint16_t port, bool reuse) {
  std::cout << (reuse ? "with" : "without") << " SO_REUSEADDR, port " << port << "\n";
  nk::UniqueFd listener;
  const int error = start_server(listener, port, reuse);
  std::cout << "  first start:           " << result(error) << "\n";
  if (error != 0) return;   // a run of this demo less than a minute ago is still in the way
  {
    // One client visits. The server hangs up first, then the client does.
    nk::UniqueFd visitor = nk::tcp_connect("127.0.0.1", port);
    nk::UniqueFd conversation(::accept(listener.get(), nullptr, nullptr));
    if (!conversation) nk::throw_errno("accept");
    conversation.reset();
    visitor.reset();
  }
  listener.reset();   // the server stops
  std::cout << "  restart at once:       " << result(start_server(listener, port, reuse)) << "\n";
  nk::UniqueFd rival;
  if (reuse) {
    std::cout << "  second server as well: " << result(start_server(rival, port, reuse)) << "\n";
  }
}

int main() {
  try {
    play(5061, false);
    play(5062, true);
  } catch (const std::exception& problem) {
    std::cerr << "restart: " << problem.what() << "\n";
    return 1;
  }
}
