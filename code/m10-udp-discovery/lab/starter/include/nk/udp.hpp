// M10 — datagrams: UDP over IPv4, with multicast and broadcast.
#pragma once
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>

#include <algorithm>
#include <chrono>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

#include "nk/address.hpp"
#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/ipv4.hpp"
#include "nk/unique_fd.hpp"

namespace nk {

// A socket for sending. The kernel gives it a free local port at the first send, and answers
// to that port arrive on the same socket.
inline UniqueFd udp_socket() {
  UniqueFd fd(::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0));
  if (!fd) throw_errno("socket");
  return fd;
}

// A socket that receives on a fixed port. There is no listen() or accept(): UDP has no
// connections, so one socket receives from everybody. To receive multicast or broadcast,
// bind to "0.0.0.0".
// No SO_REUSEADDR here: UDP has no TIME_WAIT, and on Linux the option would let a second
// program take over the port without an error.
inline UniqueFd udp_bind(std::uint16_t port, const std::string& bind_address = "127.0.0.1") {
  // TODO 1: turn bind_address and port into a SocketAddress (resolve with SOCK_DGRAM), make a
  //         socket with udp_socket(), bind it and return it. If bind() fails, throw_errno() with
  //         a text that contains address.to_string(): "which port?" is the first question.
  //         Make that text BEFORE the call, because to_string() may change errno.
  (void)port, (void)bind_address;   // delete this line
  throw std::logic_error("TODO 1: udp_bind");
}

// Sends one datagram. It goes out whole or not at all, so no loop for the rest is needed.
// Success only means that it left this program; it can still be lost on the way.
inline void udp_send(int fd, const SocketAddress& to, ByteView data) {
  // TODO 2: one sendto() with the flag MSG_NOSIGNAL. Try again after EINTR; any other error:
  //         throw_errno() with a text that names the destination, made before the call again.
  (void)fd, (void)to, (void)data;   // delete this line
  throw std::logic_error("TODO 2: udp_send");
}

struct Datagram {
  Bytes data;           // may be empty: a datagram without content is legal
  SocketAddress from;
};

// Waits for one datagram, at most `timeout`. Returns nullopt when none came.
// One datagram is read per call; if it is longer than max_size, the kernel drops the rest.
// poll() counts milliseconds in an int, so a timeout above INT_MAX ms (24 days) is refused.
inline std::optional<Datagram> udp_receive(int fd, std::chrono::milliseconds timeout,
                                           std::size_t max_size = 2048) {
  if (timeout.count() > INT_MAX) throw std::invalid_argument("udp_receive: timeout too long");
  // TODO 3: wait and receive.
  //   - Calculate ONE end time at the beginning: now + timeout.
  //   - In a loop: poll() for POLLIN for the time that is left, never less than 0.
  //       poll says 0       -> return nullopt
  //       poll fails        -> EINTR: next round of the loop; otherwise throw_errno
  //   - Then make a Datagram with room for max_size bytes, set from.length, and call recvfrom()
  //     with the flag MSG_DONTWAIT.
  //       a result >= 0     -> shrink data to that size and return the Datagram. 0 is valid!
  //       EINTR or EAGAIN   -> next round. EAGAIN is rare but real: poll() can report a
  //                            datagram that the kernel then discards as damaged.
  //       any other error   -> throw_errno
  (void)fd, (void)timeout, (void)max_size;   // delete this line
  throw std::logic_error("TODO 3: udp_receive");
}

// Subscribes the socket to a multicast group (224.0.0.0 to 239.255.255.255). `iface_addr` is
// our own address on the interface to use; "0.0.0.0" lets the kernel choose. A Pi has two
// interfaces, so what this socket sends to groups also goes out through the same one.
inline void join_multicast(int fd, const std::string& group, const std::string& iface_addr = "0.0.0.0") {
  const auto group_ip = Ipv4Addr::parse(group);
  const auto iface_ip = Ipv4Addr::parse(iface_addr);
  if (!group_ip || !iface_ip) throw std::invalid_argument("join_multicast: not an IPv4 address");

  ip_mreq request{};
  request.imr_multiaddr.s_addr = htonl(group_ip->value);
  request.imr_interface.s_addr = htonl(iface_ip->value);

  // TODO 4: two calls of setsockopt() on the level IPPROTO_IP, both checked with throw_errno():
  //   - IP_ADD_MEMBERSHIP with the whole request: receive what is sent to the group.
  //   - IP_MULTICAST_IF with request.imr_interface only: send through the same interface.
  (void)fd, (void)request;   // delete this line
  throw std::logic_error("TODO 4: join_multicast");
}

// Sending to a broadcast address disturbs every machine on the network, so the kernel makes
// us ask for permission first.
inline void enable_broadcast(int fd) {
  const int on = 1;
  if (::setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &on, sizeof on) < 0) throw_errno("SO_BROADCAST");
}

}  // namespace nk
