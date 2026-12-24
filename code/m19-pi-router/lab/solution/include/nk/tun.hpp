// M19 — A virtual network interface whose cable ends in your program: packets that Linux routes to the
// interface can be read() from the descriptor, and packets you write() to it arrive in Linux as if
// they had come in from outside. One read or write is always exactly one packet.
#pragma once
#include <fcntl.h>
#include <linux/if_tun.h>
#include <net/if.h>
#include <sys/ioctl.h>

#include <cerrno>
#include <cstring>
#include <string>
#include <utility>

#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

namespace nk {

struct TunDevice {
  UniqueFd fd;       // the interface disappears when this closes
  std::string name;  // the name the kernel really used, for example "tun0"
};

// tap=false: a TUN device, packets start at the IP header (for a router).
// tap=true:  a TAP device, packets start at the Ethernet header (for a switch).
// An empty name lets the kernel choose. Needs root or CAP_NET_ADMIN. The interface starts without
// an address and down; give it both with `ip addr add … dev NAME` and `ip link set NAME up`.
inline TunDevice open_tun(const std::string& name = "", bool tap = false) {
  ifreq request{};
  // Check first: a silently shortened name would create a different interface than you asked for.
  if (name.size() >= sizeof request.ifr_name) {
    errno = ENAMETOOLONG;
    throw_errno("interface name '" + name + "'");
  }
  std::memcpy(request.ifr_name, name.data(), name.size());  // the rest is already zero
  // IFF_NO_PI: without it the kernel puts 4 extra bytes in front of every packet.
  request.ifr_flags = static_cast<short>((tap ? IFF_TAP : IFF_TUN) | IFF_NO_PI);

  UniqueFd fd(::open("/dev/net/tun", O_RDWR | O_CLOEXEC));
  if (!fd) throw_errno("open /dev/net/tun");
  if (::ioctl(fd.get(), TUNSETIFF, &request) < 0)
    throw_errno("create tun/tap interface (needs root or CAP_NET_ADMIN)");
  return TunDevice{std::move(fd), request.ifr_name};
}

}  // namespace nk
