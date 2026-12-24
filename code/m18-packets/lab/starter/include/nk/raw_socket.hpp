// M18 — Sockets that hand you packets instead of a tidy stream of bytes.
// Both can need privileges: run with sudo, or grant the one capability that is required with
//   sudo setcap cap_net_raw+ep ./your_program
// Only watch and probe networks that are yours.
#pragma once
#include <arpa/inet.h>
#include <linux/if_ether.h>
#include <linux/if_packet.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include <cerrno>
#include <stdexcept>
#include <string>

#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

namespace nk {

// Receives a copy of every frame that enters or leaves `interface` ("eth0"), Ethernet header
// included. Use a 65536-byte buffer: the kernel may merge several TCP segments into one big frame.
inline UniqueFd packet_socket(const std::string& interface) {
  // TODO 9: if_nametoindex, socket, bind, each with its check. Lesson 1 shows the way.
  (void)interface;
  throw std::logic_error("TODO 9: packet_socket");
}

// For sending pings. The kernel gives back one of two kinds of socket, and they differ:
//   SOCK_DGRAM  no privileges, if the sysctl net.ipv4.ping_group_range includes your group.
//               The kernel sets the echo id itself; you receive only your own replies, and they
//               start at the ICMP header.
//   SOCK_RAW    needs CAP_NET_RAW. You choose the id; you receive every ICMP packet that reaches
//               this machine, and each one starts with its IPv4 header.
// Ask with getsockopt(fd, SOL_SOCKET, SO_TYPE, ...) which one you got before parsing a reply.
inline UniqueFd icmp_socket() {
  UniqueFd fd(::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, IPPROTO_ICMP));
  if (!fd && (errno == EACCES || errno == EPERM || errno == EPROTONOSUPPORT))
    fd.reset(::socket(AF_INET, SOCK_RAW | SOCK_CLOEXEC, IPPROTO_ICMP));
  if (!fd) throw_errno("ICMP socket (needs ping_group_range or CAP_NET_RAW)");
  return fd;
}

}  // namespace nk
