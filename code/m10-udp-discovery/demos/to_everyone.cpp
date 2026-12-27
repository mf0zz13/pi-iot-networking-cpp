// One datagram, many receivers: broadcast and multicast.
//   to_everyone listen [OWN-ADDRESS]                  hears both; Ctrl-C ends it
//   to_everyone broadcast BROADCAST-ADDRESS TEXT
//   to_everyone multicast TEXT [OWN-ADDRESS]
// OWN-ADDRESS chooses the interface. Without it, the kernel's routes decide.
#include <netinet/in.h>
#include <sys/socket.h>

#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>

#include "nk/address.hpp"
#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/ipv4.hpp"
#include "nk/unique_fd.hpp"

const std::string group = "239.255.42.42";
constexpr std::uint16_t port = 7060;

nk::UniqueFd open_socket() {
  nk::UniqueFd fd(::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0));
  if (!fd) nk::throw_errno("socket");
  return fd;
}

in_addr to_in_addr(const std::string& text) {
  const auto address = nk::Ipv4Addr::parse(text);
  if (!address) throw std::invalid_argument(text + " is not an IPv4 address");
  return in_addr{htonl(address->value)};
}

void send(int fd, const std::string& address, const std::string& text) {
  const nk::SocketAddress to = nk::resolve(address, port, SOCK_DGRAM).front();
  const std::string what = "send to " + to.to_string();   // before the call: it may change errno
  if (::sendto(fd, text.data(), text.size(), 0, to.data(), to.length) < 0) nk::throw_errno(what);
  std::cout << "sent to " << to.to_string() << "\n";
}

void listen(const std::string& own_address) {
  const nk::UniqueFd fd = open_socket();
  // 0.0.0.0: accept datagrams whatever address they were sent to, also a group or broadcast one.
  const nk::SocketAddress all = nk::resolve("0.0.0.0", port, SOCK_DGRAM).front();
  const std::string what = "bind " + all.to_string();
  if (::bind(fd.get(), all.data(), all.length) < 0) nk::throw_errno(what);

  ip_mreq membership{};
  membership.imr_multiaddr = to_in_addr(group);
  membership.imr_interface = to_in_addr(own_address);
  if (::setsockopt(fd.get(), IPPROTO_IP, IP_ADD_MEMBERSHIP, &membership, sizeof membership) < 0) {
    nk::throw_errno("join " + group);
  }
  std::cout << "listening on port " << port << ", member of " << group << std::endl;

  while (true) {
    nk::Bytes buffer(1500);
    nk::SocketAddress from;
    from.length = sizeof from.storage;
    const ssize_t n = ::recvfrom(fd.get(), buffer.data(), buffer.size(), 0,
                                 reinterpret_cast<sockaddr*>(&from.storage), &from.length);
    if (n < 0) nk::throw_errno("recvfrom");
    std::cout << from.to_string() << " says:\n"
              << nk::hexdump(nk::ByteView(buffer).first(static_cast<std::size_t>(n))) << std::flush;
  }
}

void broadcast(const std::string& address, const std::string& text) {
  const nk::UniqueFd fd = open_socket();
  try {
    send(fd.get(), address, text);
  } catch (const std::system_error& refused) {
    std::cout << "without permission: " << refused.what() << "\n";
  }
  const int on = 1;
  if (::setsockopt(fd.get(), SOL_SOCKET, SO_BROADCAST, &on, sizeof on) < 0) {
    nk::throw_errno("SO_BROADCAST");
  }
  send(fd.get(), address, text);
}

void multicast(const std::string& text, const std::string& own_address) {
  const nk::UniqueFd fd = open_socket();
  // A sender does not have to join. It only chooses the interface.
  const in_addr interface = to_in_addr(own_address);
  if (::setsockopt(fd.get(), IPPROTO_IP, IP_MULTICAST_IF, &interface, sizeof interface) < 0) {
    nk::throw_errno("IP_MULTICAST_IF");
  }
  send(fd.get(), group, text);
}

int main(int argc, char** argv) {
  const std::string mode = argc > 1 ? argv[1] : "";
  try {
    if (mode == "listen" && argc <= 3) {
      listen(argc > 2 ? argv[2] : "0.0.0.0");
    } else if (mode == "broadcast" && argc == 4) {
      broadcast(argv[2], argv[3]);
    } else if (mode == "multicast" && (argc == 3 || argc == 4)) {
      multicast(argv[2], argc > 3 ? argv[3] : "0.0.0.0");
    } else {
      std::cerr << "usage: to_everyone listen [OWN] | broadcast ADDRESS TEXT | multicast TEXT [OWN]\n";
      return 2;
    }
  } catch (const std::exception& problem) {
    std::cerr << "to_everyone: " << problem.what() << "\n";
    return 1;
  }
}
