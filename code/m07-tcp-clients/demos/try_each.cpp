// Calls a name: tries one address after the other, until somebody answers.
//   try_each HOST PORT         for example: try_each localhost 9000
#include <netdb.h>
#include <sys/socket.h>

#include <cerrno>
#include <cstring>
#include <exception>
#include <iostream>
#include <string>

#include "call.hpp"   // for parse_number
#include "nk/unique_fd.hpp"

std::string describe(const addrinfo& entry) {   // from lesson 3
  char host[NI_MAXHOST];
  const int code = ::getnameinfo(entry.ai_addr, entry.ai_addrlen, host, sizeof host,
                                 nullptr, 0, NI_NUMERICHOST);
  return code == 0 ? host : ::gai_strerror(code);
}

// Returns 0 if somebody answered at this address, and otherwise the errno value.
int try_address(const addrinfo& entry) {
  const nk::UniqueFd fd(::socket(entry.ai_family, SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!fd) return errno;
  if (::connect(fd.get(), entry.ai_addr, entry.ai_addrlen) == 0) return 0;
  return errno;   // copied before fd closes the socket, because close() may change errno
}

int main(int argc, char** argv) {
  if (argc != 3) {
    std::cerr << "usage: try_each HOST PORT\n";
    return 2;
  }
  try {
    parse_number(argv[2], 1, 65535);   // getaddrinfo would not notice 70000
  } catch (const std::exception& problem) {
    std::cerr << "try_each: " << problem.what() << "\n";
    return 2;
  }

  addrinfo hints{};
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  hints.ai_flags = AI_NUMERICSERV;
  addrinfo* list = nullptr;
  const int code = ::getaddrinfo(argv[1], argv[2], &hints, &list);
  if (code != 0) {
    std::cerr << argv[1] << ": " << ::gai_strerror(code) << "\n";
    return 1;
  }

  int last_error = 0;
  bool connected = false;
  for (const addrinfo* entry = list; entry != nullptr && !connected; entry = entry->ai_next) {
    last_error = try_address(*entry);
    connected = last_error == 0;
    std::cout << describe(*entry) << ": " << (connected ? "connected" : std::strerror(last_error)) << "\n";
  }
  ::freeaddrinfo(list);

  if (!connected) {
    std::cerr << "no address of " << argv[1] << " works, the last one said: " << std::strerror(last_error) << "\n";
    return 1;
  }
}
