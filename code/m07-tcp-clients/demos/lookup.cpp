// Turns a name into addresses, then tries every address in turn.
//   lookup HOST PORT           for example: lookup localhost 5000
#include <netdb.h>       // getaddrinfo(), getnameinfo(), gai_strerror()
#include <sys/socket.h>

#include <cerrno>
#include <cstring>
#include <iostream>
#include <string>

#include "nk/unique_fd.hpp"

// The address as text, for either family.
std::string describe(const addrinfo& entry) {
  char host[NI_MAXHOST];
  const int code = ::getnameinfo(entry.ai_addr, entry.ai_addrlen, host, sizeof host,
                                 nullptr, 0, NI_NUMERICHOST);
  if (code != 0) return ::gai_strerror(code);
  return (entry.ai_family == AF_INET6 ? "IPv6  " : "IPv4  ") + std::string(host);
}

// Returns 0 if somebody answered there, otherwise the errno value.
int try_address(const addrinfo& entry) {
  const nk::UniqueFd fd(::socket(entry.ai_family, SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!fd) return errno;
  return ::connect(fd.get(), entry.ai_addr, entry.ai_addrlen) == 0 ? 0 : errno;
}

int main(int argc, char** argv) {
  if (argc != 3) {
    std::cerr << "usage: lookup HOST PORT\n";
    return 2;
  }
  addrinfo hints{};
  hints.ai_family = AF_UNSPEC;      // IPv4 or IPv6, we take both
  hints.ai_socktype = SOCK_STREAM;  // we want to use TCP

  addrinfo* list = nullptr;
  const int code = ::getaddrinfo(argv[1], argv[2], &hints, &list);
  if (code != 0) {  // not errno: this function has its own error numbers
    std::cerr << argv[1] << ": " << ::gai_strerror(code) << "\n";
    return 1;
  }

  bool connected = false;
  for (const addrinfo* entry = list; entry != nullptr && !connected; entry = entry->ai_next) {
    const int error = try_address(*entry);
    connected = error == 0;
    std::cout << describe(*entry) << "  " << (connected ? "connected" : std::strerror(error)) << "\n";
  }
  ::freeaddrinfo(list);  // the list was allocated for us; we must give it back
  return connected ? 0 : 1;
}
