// M08 — the server side of TCP.
#pragma once
#include <sys/socket.h>

#include <cstdint>
#include <string>
#include <utility>

#include "nk/address.hpp"
#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

namespace nk {

// Opens a listening socket. The default address 127.0.0.1 accepts only programs on this
// machine; pass "0.0.0.0" to let the whole network in. Port 0 lets the kernel choose a free
// port: find out which one with local_port().
inline UniqueFd tcp_listen(std::uint16_t port, const std::string& bind_address = "127.0.0.1",
                           int backlog = 64) {
  const SocketAddress address = resolve(bind_address, port, SOCK_STREAM).front();
  const std::string what = "bind " + address.to_string();   // before the call: it may change errno
  UniqueFd fd(::socket(address.family(), SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!fd) throw_errno("socket");

  // Old connections stay in TIME_WAIT for a minute after the server stops. Without this
  // option, bind() would refuse the port for that minute and a restart would fail.
  const int on = 1;
  if (::setsockopt(fd.get(), SOL_SOCKET, SO_REUSEADDR, &on, sizeof on) < 0) throw_errno("SO_REUSEADDR");
  if (::bind(fd.get(), address.data(), address.length) < 0) throw_errno(what);
  if (::listen(fd.get(), backlog) < 0) throw_errno("listen");
  return fd;
}

struct Accepted {
  UniqueFd fd;          // the conversation with this one client
  SocketAddress peer;   // who called
};

// Waits for the next client.
inline Accepted tcp_accept(int listen_fd) {
  while (true) {
    SocketAddress peer;
    peer.length = sizeof peer.storage;   // in: the space we have. out: the size of the address
    // accept4 sets close-on-exec at once; plain accept() does not pass it on to the new socket.
    UniqueFd fd(::accept4(listen_fd, reinterpret_cast<sockaddr*>(&peer.storage), &peer.length,
                          SOCK_CLOEXEC));
    if (fd) return {std::move(fd), peer};
    // ECONNABORTED: a client gave up while it was still in the queue. That is the client's
    // problem and must not stop the server.
    if (errno != EINTR && errno != ECONNABORTED) throw_errno("accept");
  }
}

// The port that a socket is bound to on our side.
inline std::uint16_t local_port(int fd) {
  SocketAddress address;
  address.length = sizeof address.storage;
  if (::getsockname(fd, reinterpret_cast<sockaddr*>(&address.storage), &address.length) < 0) {
    throw_errno("getsockname");
  }
  return address.port();
}

}  // namespace nk
