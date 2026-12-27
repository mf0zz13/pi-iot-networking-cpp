// How big may a datagram be?
//   how_big ADDRESS [PORT]       nobody has to listen there; we only look at the sending side
// Every size is sent twice: normally, and with "do not cut this into pieces".
#include <netinet/in.h>
#include <sys/socket.h>

#include <cerrno>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>

#include "nk/address.hpp"
#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

std::string try_to_send(const nk::SocketAddress& to, std::size_t size, bool may_be_cut) {
  const nk::UniqueFd fd(::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0));
  if (!fd) nk::throw_errno("socket");
  // WANT: cut what is too big. PROBE: never cut, and refuse what is bigger than the link's MTU.
  const int mode = may_be_cut ? IP_PMTUDISC_WANT : IP_PMTUDISC_PROBE;
  if (::setsockopt(fd.get(), IPPROTO_IP, IP_MTU_DISCOVER, &mode, sizeof mode) < 0) {
    nk::throw_errno("IP_MTU_DISCOVER");
  }
  const nk::Bytes data(size, 'x');
  if (::sendto(fd.get(), data.data(), data.size(), 0, to.data(), to.length) < 0) {
    return std::strerror(errno);
  }
  return "sent";
}

int main(int argc, char** argv) {
  if (argc < 2) {
    std::cerr << "usage: how_big ADDRESS [PORT]\n";
    return 2;
  }
  try {
    const auto port = static_cast<std::uint16_t>(argc > 2 ? std::stoi(argv[2]) : 7050);
    const nk::SocketAddress to = nk::resolve(argv[1], port, SOCK_DGRAM).front();
    for (const std::size_t size : {40, 1472, 1473, 4000, 65507, 65508}) {
      std::cout << size << " bytes: " << try_to_send(to, size, true)
                << "  |  in one piece: " << try_to_send(to, size, false) << "\n";
    }
  } catch (const std::exception& problem) {
    std::cerr << "how_big: " << problem.what() << "\n";
    return 1;
  }
}
