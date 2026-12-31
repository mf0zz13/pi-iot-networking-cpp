// M07 — socket addresses, and turning host names into them.
#pragma once
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include <cstdint>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "nk/error.hpp"

namespace nk {

// The socket API has one address struct per family (sockaddr_in for IPv4, sockaddr_in6 for
// IPv6). sockaddr_storage is big enough for any of them; `length` says how much is in use.
struct SocketAddress {
  sockaddr_storage storage{};
  socklen_t length = 0;

  const sockaddr* data() const { return reinterpret_cast<const sockaddr*>(&storage); }
  int family() const { return storage.ss_family; }

  // ntohs: the port sits in the struct in network byte order.
  std::uint16_t port() const {
    // TODO 1: AF_INET: look at `storage` as a sockaddr_in and return its sin_port.
    //         AF_INET6: the same with sockaddr_in6 and sin6_port. Any other family: 0.
    //         Mind the byte order.
    throw std::logic_error("TODO 1: SocketAddress::port");
  }

  // "192.168.1.10:8080" or "[fe80::1%eth0]:8080". The brackets keep the port apart from the
  // colons of the IPv6 address.
  std::string to_string() const {
    // TODO 2: let getnameinfo() write the numeric address into a char array, then add the port.
    //         If getnameinfo fails, return "(unknown address)".
    throw std::logic_error("TODO 2: SocketAddress::to_string");
  }
};

// Looks up `host` (a name or a numeric address). One name can have several addresses, for
// example an IPv6 and an IPv4 one: try them in order. `socktype` is SOCK_STREAM or SOCK_DGRAM.
// This call can block for several seconds while it waits for a DNS server.
inline std::vector<SocketAddress> resolve(const std::string& host, std::uint16_t port, int socktype) {
  const std::string what = "resolve " + host;   // before the call: making a text may change errno
  addrinfo* raw = nullptr;
  // TODO 3: fill in an addrinfo with hints (both families welcome, this socktype, and
  //         ai_flags = AI_NUMERICSERV because the port is already a number), then call
  //         getaddrinfo() so that `raw` points to the list.
  //         It fails with EAI_SYSTEM: throw_errno(what).
  //         It fails with another code: throw std::runtime_error("resolve HOST: REASON"),
  //         where REASON comes from gai_strerror().
  //         The three lines below (two with (void), one with throw) only keep the compiler
  //         quiet: replace them with your code.
  (void)port;
  (void)socktype;
  if (raw == nullptr) throw std::logic_error("TODO 3: " + what);

  // Given: a unique_ptr that calls freeaddrinfo() instead of delete. From here on the list is
  // freed on every way out of this function, exceptions included.
  const std::unique_ptr<addrinfo, void (*)(addrinfo*)> list(raw, ::freeaddrinfo);

  std::vector<SocketAddress> result;
  // TODO 4: walk the list from list.get() along ai_next. Copy each address (ai_addr, which is
  //         ai_addrlen bytes long) into a SocketAddress of its own, and add it to `result`.
  return result;
}

}  // namespace nk
