// Looks up a name, and prints every address that belongs to it.
//   phone_book HOST            for example: phone_book localhost
#include <netdb.h>       // getaddrinfo(), getnameinfo(), gai_strerror()
#include <sys/socket.h>

#include <iostream>
#include <string>

// The address as text, for either family.
std::string describe(const addrinfo& entry) {
  char host[NI_MAXHOST];
  const int code = ::getnameinfo(entry.ai_addr, entry.ai_addrlen, host, sizeof host,
                                 nullptr, 0, NI_NUMERICHOST);
  if (code != 0) return ::gai_strerror(code);
  return (entry.ai_family == AF_INET6 ? "IPv6  " : "IPv4  ") + std::string(host);
}

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: phone_book HOST\n";
    return 2;
  }
  addrinfo hints{};
  hints.ai_family = AF_UNSPEC;      // IPv4 or IPv6, both are welcome
  hints.ai_socktype = SOCK_STREAM;  // we want to use TCP
  hints.ai_flags = AI_NUMERICSERV;  // the port below is a number, not a name

  addrinfo* list = nullptr;
  const int code = ::getaddrinfo(argv[1], "9000", &hints, &list);
  if (code != 0) {   // not errno: this function has error numbers of its own
    std::cerr << argv[1] << ": " << ::gai_strerror(code) << "\n";
    return 1;
  }
  for (const addrinfo* entry = list; entry != nullptr; entry = entry->ai_next) {
    std::cout << describe(*entry) << "\n";
  }
  ::freeaddrinfo(list);   // the list was made for us, and nobody else gives it back
}
