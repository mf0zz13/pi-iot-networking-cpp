// A network interface whose cable ends in this program. Behind it live 254 computers that do not
// exist: the program answers every ping to any of them. Needs sudo (or CAP_NET_ADMIN).
#include <fcntl.h>
#include <linux/if_tun.h>
#include <net/if.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <algorithm>
#include <cstring>
#include <iostream>

#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/packet.hpp"
#include "nk/unique_fd.hpp"

// Turns an echo request into its reply, in place. False if it is anything else.
bool answer(nk::Bytes& packet) {
  nk::ByteReader in(packet);
  const auto ip = nk::Ipv4Header::parse(in);
  if (ip.protocol != nk::Ipv4Header::kIcmp || ip.is_fragment()) return false;
  const std::size_t icmp_at = in.position();
  const auto icmp = nk::IcmpHeader::parse(in);
  if (icmp.type != nk::IcmpHeader::kEchoRequest) return false;
  std::cout << "ping for " << ip.dst.to_string() << ", seq " << icmp.seq << std::endl;

  // Bytes 12 to 15 are the sender, 16 to 19 the receiver. Swapping them does not change the sum,
  // so the checksum of the IP header stays right.
  std::swap_ranges(packet.begin() + 12, packet.begin() + 16, packet.begin() + 16);

  packet[icmp_at] = nk::IcmpHeader::kEchoReply;
  packet[icmp_at + 2] = packet[icmp_at + 3] = 0;   // the ICMP checksum covers the type: new one
  const auto sum = nk::internet_checksum(nk::ByteView(packet).subspan(icmp_at));
  packet[icmp_at + 2] = static_cast<std::uint8_t>(sum >> 8);
  packet[icmp_at + 3] = static_cast<std::uint8_t>(sum & 0xFF);
  return true;
}

int main() {
  try {
    const nk::UniqueFd tun(::open("/dev/net/tun", O_RDWR | O_CLOEXEC));
    if (!tun) nk::throw_errno("open /dev/net/tun");

    ifreq request{};
    std::strcpy(request.ifr_name, "ghost0");    // at most 15 characters and a zero
    request.ifr_flags = IFF_TUN | IFF_NO_PI;    // IP packets, and nothing in front of them
    if (::ioctl(tun.get(), TUNSETIFF, &request) < 0) nk::throw_errno("create ghost0 (needs sudo)");
    std::cout << request.ifr_name << " exists while I run. Ctrl-C ends it." << std::endl;

    nk::Bytes buffer(65536);
    while (true) {
      const ssize_t got = ::read(tun.get(), buffer.data(), buffer.size());   // one whole packet
      if (got < 0) nk::throw_errno("read ghost0");
      nk::Bytes packet(buffer.begin(), buffer.begin() + got);
      try {
        if (packet.at(0) >> 4 != 4) {
          std::cout << "version " << (packet[0] >> 4) << ", " << got << " bytes: ignored" << std::endl;
        } else if (answer(packet)) {
          if (::write(tun.get(), packet.data(), packet.size()) < 0) nk::throw_errno("write ghost0");
        }
      } catch (const nk::ParseError& problem) {
        std::cout << "ignored: " << problem.what() << std::endl;
      }
    }
  } catch (const std::system_error& problem) {
    std::cerr << "ghost: " << problem.what() << "\n";
    return 1;
  }
}
