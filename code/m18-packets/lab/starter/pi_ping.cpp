// A small ping. Usage: lab_pi_ping IPV4-ADDRESS [COUNT]
// Normally needs no privileges. Ping your own machines.
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

#include "nk/address.hpp"
#include "nk/packet.hpp"
#include "nk/raw_socket.hpp"
#include "nk/tcp.hpp"

using Clock = std::chrono::steady_clock;
using std::chrono::milliseconds;

// icmp_socket() returns one of two kinds of socket. Only a raw one delivers the IPv4 header too.
bool is_raw(int fd) {
  int type = 0;
  socklen_t length = sizeof type;
  if (::getsockopt(fd, SOL_SOCKET, SO_TYPE, &type, &length) < 0) nk::throw_errno("SO_TYPE");
  return type == SOCK_RAW;
}

// Is this the reply that we are waiting for? Anything else is somebody else's mail.
bool is_our_reply(nk::ByteView message, bool raw, std::uint16_t id, std::uint16_t seq) {
  try {
    nk::ByteReader in(message);
    if (raw) nk::Ipv4Header::parse(in);
    const nk::ByteView icmp_bytes = message.subspan(in.position());
    const auto icmp = nk::IcmpHeader::parse(in);
    if (icmp.type != nk::IcmpHeader::kEchoReply || icmp.seq != seq) return false;
    if (raw && icmp.id != id) return false;   // without raw, the kernel chose the id and checks it
    return nk::internet_checksum(icmp_bytes) == 0;
  } catch (const nk::ParseError&) {
    return false;
  }
}

// Returns the round-trip time, or nullopt if no answer came in time.
std::optional<double> ping_once(int fd, const nk::SocketAddress& target, std::uint16_t id,
                                std::uint16_t seq, milliseconds patience) {
  const nk::Bytes request = nk::build_icmp_echo(id, seq, nk::as_bytes("hello from my own ping"));
  const auto start = Clock::now();
  if (::sendto(fd, request.data(), request.size(), 0, target.data(), target.length) < 0) {
    nk::throw_errno("send ping");
  }
  nk::Bytes buffer(2048);
  while (true) {
    const auto left = std::chrono::duration_cast<milliseconds>(start + patience - Clock::now());
    if (left.count() <= 0) return std::nullopt;   // junk must not extend the wait
    nk::set_io_timeout(fd, left);
    const ssize_t size = ::recv(fd, buffer.data(), buffer.size(), 0);
    if (size < 0) {
      if (errno == EAGAIN || errno == EINTR) continue;
      nk::throw_errno("receive reply");
    }
    const auto message = nk::ByteView(buffer).first(static_cast<std::size_t>(size));
    if (is_our_reply(message, is_raw(fd), id, seq)) {
      return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    }
  }
}

int main(int argc, char** argv) {
  if (argc < 2 || argc > 3) {
    std::cerr << "usage: lab_pi_ping IPV4-ADDRESS [COUNT]\n";
    return 2;
  }
  int count = 4;
  if (argc > 2) {
    const std::string_view text = argv[2];
    std::from_chars(text.data(), text.data() + text.size(), count);
    count = std::clamp(count, 1, 100);
  }
  if (!nk::Ipv4Addr::parse(argv[1])) {
    std::cerr << "lab_pi_ping: not an IPv4 address: " << argv[1] << "\n";
    return 2;
  }
  try {
    const nk::SocketAddress target = nk::resolve(argv[1], 0, SOCK_DGRAM).front();
    const nk::UniqueFd fd = nk::icmp_socket();
    const auto id = static_cast<std::uint16_t>(::getpid());
    int answers = 0;
    for (int i = 1; i <= count; ++i) {
      if (i > 1) std::this_thread::sleep_for(std::chrono::seconds(1));   // be polite
      const auto ms = ping_once(fd.get(), target, id, static_cast<std::uint16_t>(i), milliseconds(1000));
      std::cout << "seq " << i << ": ";
      if (ms) {
        ++answers;
        std::cout << std::fixed << std::setprecision(2) << *ms << " ms" << std::endl;
      } else {
        std::cout << "no answer" << std::endl;
      }
    }
    std::cout << answers << " of " << count << " answered\n";
    return answers > 0 ? 0 : 1;
  } catch (const std::system_error& problem) {
    std::cerr << "lab_pi_ping: " << problem.what() << "\n";
    return 1;
  }
}
