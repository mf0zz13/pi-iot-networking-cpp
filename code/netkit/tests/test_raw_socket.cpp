#include <nktest.hpp>
#include <poll.h>

#include "nk/packet.hpp"
#include "nk/raw_socket.hpp"

using namespace nk;

namespace {
// Runs `make`; prints why and returns an empty descriptor if this machine does not allow it.
UniqueFd or_skip(const std::function<UniqueFd()>& make) {
  try { return make(); }
  catch (const std::system_error& e) {
    if (e.code().value() != EPERM && e.code().value() != EACCES) throw;
    std::cout << "  SKIP  not permitted here: " << e.what() << "\n";
    return UniqueFd();
  }
}

std::optional<Bytes> receive(int fd, int timeout_ms) {
  pollfd p{fd, POLLIN, 0};
  if (::poll(&p, 1, timeout_ms) <= 0) return std::nullopt;
  Bytes buffer(65536);
  const ssize_t n = ::recv(fd, buffer.data(), buffer.size(), 0);
  if (n < 0) return std::nullopt;
  buffer.resize(static_cast<std::size_t>(n));
  return buffer;
}

void ping_loopback(int fd, std::uint16_t seq) {
  sockaddr_in to{};
  to.sin_family = AF_INET;
  to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  const Bytes ping = build_icmp_echo(4242, seq, as_bytes("odd"));
  if (::sendto(fd, ping.data(), ping.size(), 0, reinterpret_cast<sockaddr*>(&to), sizeof to) < 0)
    throw_errno("sendto");
}
}  // namespace

TEST_CASE("packet_socket reports an unknown interface") {
  CHECK_THROWS(packet_socket("no-such-if0"), std::system_error);
  CHECK_THROWS(packet_socket(""), std::system_error);
}

TEST_CASE("icmp_socket: the kernel answers our ping") {
  const UniqueFd fd = or_skip(icmp_socket);
  if (!fd) return;
  int type = 0;
  socklen_t size = sizeof type;
  CHECK_EQ(::getsockopt(fd.get(), SOL_SOCKET, SO_TYPE, &type, &size), 0);
  ping_loopback(fd.get(), 77);
  while (const auto reply = receive(fd.get(), 2000)) {
    ByteReader in(*reply);
    if (type == SOCK_RAW) Ipv4Header::parse(in);
    const auto icmp = IcmpHeader::parse(in);
    if (icmp.type == IcmpHeader::kEchoReply && icmp.seq == 77) {
      CHECK_EQ(to_text(in.bytes(in.remaining())), "odd");
      return;
    }
  }
  CHECK(!"an echo reply within 2 seconds");
}

TEST_CASE("packet_socket sees a ping on lo") {
  const UniqueFd sniffer = or_skip([] { return packet_socket("lo"); });
  const UniqueFd pinger = or_skip(icmp_socket);
  if (!sniffer || !pinger) return;
  ping_loopback(pinger.get(), 78);
  bool request = false, reply = false;
  while (const auto frame = receive(sniffer.get(), request && reply ? 0 : 2000)) {
    std::string line;
    try { line = describe_frame(*frame); } catch (const ParseError&) { continue; }
    if (line.find("seq=78") == std::string::npos) continue;
    request |= line.starts_with("ICMP 127.0.0.1 > 127.0.0.1 echo request");
    reply |= line.starts_with("ICMP 127.0.0.1 > 127.0.0.1 echo reply");
  }
  CHECK(request);
  CHECK(reply);
}

TEST_MAIN()
