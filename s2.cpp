#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>

#include <chrono>
#include <cstdint>
#include <iostream>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>

#include "nk/address.hpp"
#include "nk/bench.hpp"
#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/ipv4.hpp"
#include "nk/unique_fd.hpp"

const std::string group = "239.255.42.42";
constexpr std::uint16_t bell_port = 7040;

// ---- step 1: the message -----------------------------------------------------------

struct Ring {
  std::uint32_t session;   // chosen anew at every start of the bell
  std::uint32_t number;
};

nk::Bytes encode_ring(const Ring& ring) {
  return nk::ByteWriter().text("BELL").u32(ring.session).u32(ring.number).take();
}

Ring parse_ring(nk::ByteView datagram) {
  nk::ByteReader reader(datagram);
  if (nk::to_text(reader.bytes(4)) != "BELL") throw nk::ParseError("not a bell");
  const std::uint32_t session = reader.u32();
  const std::uint32_t number = reader.u32();
  if (reader.remaining() != 0) throw nk::ParseError("too long");
  return {session, number};
}
nk::UniqueFd open_socket() {
  nk::UniqueFd fd(::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0));
  if (!fd) nk::throw_errno("socket");
  return fd;
}

void listen(std::uint16_t port) {
  const nk::UniqueFd fd = open_socket();
  const nk::SocketAddress all = nk::resolve("0.0.0.0", port, SOCK_DGRAM).front();
  if (::bind(fd.get(), all.data(), all.length) < 0) nk::throw_errno("bind " + all.to_string());
  ip_mreq membership{};   // imr_interface stays 0.0.0.0: the kernel chooses
  membership.imr_multiaddr.s_addr = htonl(nk::Ipv4Addr::parse(group).value().value);
  if (::setsockopt(fd.get(), IPPROTO_IP, IP_ADD_MEMBERSHIP, &membership, sizeof membership) < 0) {
    nk::throw_errno("join " + group);
  }
  std::cout << "listening on port " << port << std::endl;

  while (true) {
    std::uint8_t buffer[64];
    const ssize_t n = ::recvfrom(fd.get(), buffer, sizeof buffer, 0, nullptr, nullptr);
    if (n < 0) nk::throw_errno("recvfrom");
    try {
      const Ring ring = parse_ring(nk::ByteView(buffer, static_cast<std::size_t>(n)));
      std::cout << "ring " << ring.number << std::endl;
    } catch (const nk::ParseError& problem) {
      std::cout << "ignored a datagram: " << problem.what() << std::endl;
    }
  }
}
int main() {
  try {
    listen(bell_port);
  } catch (const std::exception& problem) {
    std::cerr << "doorbell: " << problem.what() << "\n";
    return 1;
  }
}
