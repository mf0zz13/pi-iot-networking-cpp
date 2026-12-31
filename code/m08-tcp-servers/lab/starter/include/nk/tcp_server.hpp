// M08 — the server side of TCP.
#pragma once
#include <sys/socket.h>

#include <cstdint>
#include <stdexcept>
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

  // TODO 1: make a stream socket of address.family(), close-on-exec, owned by a UniqueFd.
  //         Then switch SO_REUSEADDR on, so that a restart does not have to wait for old
  //         connections in TIME_WAIT.
  // TODO 2: bind it to `address`, listen with `backlog`, and return it.
  // Every call can fail: throw_errno() with "socket", "SO_REUSEADDR", "bind ADDRESS:PORT" or
  // "listen". ADDRESS:PORT is address.to_string(). When do you have to make that text?
  (void)backlog;   // delete this line
  throw std::logic_error("TODO 1 and 2: tcp_listen on " + address.to_string());
}

struct Accepted {
  UniqueFd fd;          // the conversation with this one client
  SocketAddress peer;   // who called
};

// Waits for the next client.
inline Accepted tcp_accept(int listen_fd) {
  // TODO 3: accept4() one client, close-on-exec, and return its descriptor and its address.
  //         Set peer.length before EVERY call: it tells the kernel how much space there is.
  //         EINTR (a signal came) and ECONNABORTED (the client gave up while it was queueing)
  //         mean "try again". Any other error: throw_errno("accept").
  (void)listen_fd;   // delete this line
  throw std::logic_error("TODO 3: tcp_accept");
}

// The port that a socket is bound to on our side.
inline std::uint16_t local_port(int fd) {
  // TODO 4: ask getsockname(). It fills in a SocketAddress the same way accept4() does.
  (void)fd;   // delete this line
  throw std::logic_error("TODO 4: local_port");
}

}  // namespace nk
