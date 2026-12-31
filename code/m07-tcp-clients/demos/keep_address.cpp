// Copies addresses out of the list, frees the list, and can still read them.
//   keep_address HOST PORT     for example: keep_address localhost 9000
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include <cstdint>
#include <cstring>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "call.hpp"   // for parse_number

struct Kept {
  sockaddr_storage storage{};   // room for an address of any family
  socklen_t length = 0;         // how much of the room is in use
};

std::uint16_t port_of(const Kept& address) {
  if (address.storage.ss_family == AF_INET) {
    return ntohs(reinterpret_cast<const sockaddr_in*>(&address.storage)->sin_port);
  }
  if (address.storage.ss_family == AF_INET6) {
    return ntohs(reinterpret_cast<const sockaddr_in6*>(&address.storage)->sin6_port);
  }
  return 0;
}

std::vector<Kept> look_up(const std::string& host, int port) {
  addrinfo hints{};
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  hints.ai_flags = AI_NUMERICSERV;
  addrinfo* list = nullptr;
  const int code = ::getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &list);
  if (code != 0) throw std::runtime_error(host + ": " + ::gai_strerror(code));
  std::vector<Kept> result;
  for (const addrinfo* entry = list; entry != nullptr; entry = entry->ai_next) {
    Kept address;
    std::memcpy(&address.storage, entry->ai_addr, entry->ai_addrlen);   // the bytes, not the pointer
    address.length = entry->ai_addrlen;
    result.push_back(address);
  }
  ::freeaddrinfo(list);
  return result;
}

int main(int argc, char** argv) {
  if (argc != 3) {
    std::cerr << "usage: keep_address HOST PORT\n";
    return 2;
  }
  std::cout << "sockaddr " << sizeof(sockaddr) << " bytes, sockaddr_in " << sizeof(sockaddr_in)
            << ", sockaddr_in6 " << sizeof(sockaddr_in6) << ", sockaddr_storage "
            << sizeof(sockaddr_storage) << "\n";
  try {
    const int port = parse_number(argv[2], 1, 65535);   // getaddrinfo would not notice 70000
    for (const Kept& address : look_up(argv[1], port)) {
      std::cout << "family " << address.storage.ss_family << ", " << address.length
                << " bytes, port " << port_of(address) << "\n";
    }
  } catch (const std::exception& problem) {
    std::cerr << "keep_address: " << problem.what() << "\n";
    return 1;
  }
}
