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
#include <stdexcept>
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
  // TODO 1: a) If `name` does not fit into ifr_name together with a zero byte at the end, set errno
  //            to ENAMETOOLONG and throw_errno. Do this before you open anything.
  //         b) Fill an ifreq: the name, and the flags. IFF_TUN or IFF_TAP, always with IFF_NO_PI.
  //         c) Open /dev/net/tun for reading and writing, with O_CLOEXEC.
  //         d) ioctl TUNSETIFF. The kernel writes the name it really used into the ifreq.
  //         e) Return the descriptor and that name.
  (void)name;   // delete this line
  (void)tap;    // and this one
  throw std::logic_error("TODO 1: open_tun");
}

}  // namespace nk
