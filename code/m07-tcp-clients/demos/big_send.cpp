// Sends 8 MiB and shows how much each send() really accepted.
//   big_send IP PORT
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>

#include <cerrno>
#include <iostream>
#include <string>

#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/ipv4.hpp"
#include "nk/unique_fd.hpp"

nk::UniqueFd connect_to(const std::string& ip, int port) {  // as in lesson 3
  sockaddr_in peer{};
  peer.sin_family = AF_INET;
  peer.sin_port = htons(static_cast<std::uint16_t>(port));
  peer.sin_addr.s_addr = htonl(nk::Ipv4Addr::parse(ip).value().value);
  nk::UniqueFd fd(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!fd) nk::throw_errno("socket");
  if (::connect(fd.get(), reinterpret_cast<const sockaddr*>(&peer), sizeof peer) != 0) {
    nk::throw_errno("connect");
  }
  return fd;
}

int main(int argc, char** argv) {
  if (argc != 3) {
    std::cerr << "usage: big_send IP PORT\n";
    return 2;
  }
  try {
    const nk::UniqueFd fd = connect_to(argv[1], std::stoi(argv[2]));
    const timeval two_seconds{2, 0};  // lesson 4, for the sending direction
    if (::setsockopt(fd.get(), SOL_SOCKET, SO_SNDTIMEO, &two_seconds, sizeof two_seconds) != 0) {
      nk::throw_errno("setsockopt");
    }

    const nk::Bytes data(8 * 1024 * 1024, 'x');
    nk::ByteView rest = data;  // the part that the kernel has not accepted yet
    for (int number = 1; !rest.empty(); ++number) {
      const ssize_t sent = ::send(fd.get(), rest.data(), rest.size(), MSG_NOSIGNAL);
      std::cout << "send #" << number << ": offered " << rest.size() << ", ";
      if (sent < 0) {
        if (errno != EAGAIN) nk::throw_errno("send");
        std::cout << "no room for 2 seconds, trying again\n";
        continue;
      }
      std::cout << "accepted " << sent << "\n";
      rest = rest.subspan(static_cast<std::size_t>(sent));  // step over what was accepted
    }
    std::cout << "the kernel has accepted all " << data.size() << " bytes\n";
  } catch (const std::exception& problem) {
    std::cerr << problem.what() << "\n";
    return 1;
  }
}
