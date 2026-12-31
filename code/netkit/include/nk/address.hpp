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
    if (family() == AF_INET) return ntohs(reinterpret_cast<const sockaddr_in*>(&storage)->sin_port);
    if (family() == AF_INET6) return ntohs(reinterpret_cast<const sockaddr_in6*>(&storage)->sin6_port);
    return 0;
  }

  // "192.168.1.10:8080" or "[fe80::1%eth0]:8080". The brackets keep the port apart from the
  // colons of the IPv6 address.
  std::string to_string() const {
    char host[NI_MAXHOST];
    // NI_NUMERICHOST: print the number, do not go and ask DNS for a name.
    if (::getnameinfo(data(), length, host, sizeof host, nullptr, 0, NI_NUMERICHOST) != 0) {
      return "(unknown address)";
    }
    const std::string text = family() == AF_INET6 ? '[' + std::string(host) + ']' : host;
    return text + ':' + std::to_string(port());
  }
};

// Looks up `host` (a name or a numeric address). One name can have several addresses, for
// example an IPv6 and an IPv4 one: try them in order. `socktype` is SOCK_STREAM or SOCK_DGRAM.
// This call can block for several seconds while it waits for a DNS server.
inline std::vector<SocketAddress> resolve(const std::string& host, std::uint16_t port, int socktype) {
  addrinfo hints{};
  hints.ai_family = AF_UNSPEC;       // IPv4 and IPv6 are both welcome
  hints.ai_socktype = socktype;
  hints.ai_flags = AI_NUMERICSERV;   // the port is already a number

  const std::string what = "resolve " + host;   // before the call: making a text may change errno
  addrinfo* raw = nullptr;
  const int code = ::getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &raw);
  if (code == EAI_SYSTEM) throw_errno(what);
  // getaddrinfo has its own error codes and does not use errno for them.
  if (code != 0) throw std::runtime_error(what + ": " + ::gai_strerror(code));
  const std::unique_ptr<addrinfo, void (*)(addrinfo*)> list(raw, ::freeaddrinfo);

  std::vector<SocketAddress> result;
  for (const addrinfo* entry = list.get(); entry != nullptr; entry = entry->ai_next) {
    SocketAddress address;
    std::memcpy(&address.storage, entry->ai_addr, entry->ai_addrlen);
    address.length = entry->ai_addrlen;
    result.push_back(address);
  }
  return result;
}

}  // namespace nk
