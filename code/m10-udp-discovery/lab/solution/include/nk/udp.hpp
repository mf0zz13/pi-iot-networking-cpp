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
  const SocketAddress address = resolve(bind_address, port, SOCK_DGRAM).front();
  const std::string what = "bind " + address.to_string();   // before the call: it may change errno
  UniqueFd fd = udp_socket();
  if (::bind(fd.get(), address.data(), address.length) < 0) throw_errno(what);
  return fd;
}

// Sends one datagram. It goes out whole or not at all, so no loop for the rest is needed.
// Success only means that it left this program; it can still be lost on the way.
inline void udp_send(int fd, const SocketAddress& to, ByteView data) {
  const std::string what = "send to " + to.to_string();   // before the call: it may change errno
  while (::sendto(fd, data.data(), data.size(), MSG_NOSIGNAL, to.data(), to.length) < 0) {
    if (errno != EINTR) throw_errno(what);
  }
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
  using Clock = std::chrono::steady_clock;
  // A fixed end time, so that interruptions cannot make the total wait longer.
  const Clock::time_point deadline = Clock::now() + timeout;
  while (true) {
    const auto left = std::chrono::ceil<std::chrono::milliseconds>(deadline - Clock::now());
    pollfd waiter{fd, POLLIN, 0};
    const int ready = ::poll(&waiter, 1, static_cast<int>(std::max<std::int64_t>(left.count(), 0)));
    if (ready == 0) return std::nullopt;
    if (ready < 0) {
      if (errno == EINTR) continue;
      throw_errno("poll");
    }

    Datagram result;
    result.data.resize(max_size);
    result.from.length = sizeof result.from.storage;
    // MSG_DONTWAIT: poll() can report a datagram that the kernel then discards because its
    // checksum is wrong. A normal recvfrom() would now block for longer than `timeout`.
    const ssize_t received =
        ::recvfrom(fd, result.data.data(), result.data.size(), MSG_DONTWAIT,
                   reinterpret_cast<sockaddr*>(&result.from.storage), &result.from.length);
    if (received >= 0) {
      result.data.resize(static_cast<std::size_t>(received));
      return result;
    }
    if (errno != EINTR && errno != EAGAIN) throw_errno("recvfrom");
  }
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
  if (::setsockopt(fd, IPPROTO_IP, IP_ADD_MEMBERSHIP, &request, sizeof request) < 0) {
    throw_errno("join multicast group " + group);
  }
  if (::setsockopt(fd, IPPROTO_IP, IP_MULTICAST_IF, &request.imr_interface,
                   sizeof request.imr_interface) < 0) {
    throw_errno("IP_MULTICAST_IF");
  }
}

// Sending to a broadcast address disturbs every machine on the network, so the kernel makes
// us ask for permission first.
inline void enable_broadcast(int fd) {
  const int on = 1;
  if (::setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &on, sizeof on) < 0) throw_errno("SO_BROADCAST");
}

}  // namespace nk
