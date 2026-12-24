// open_tun. Making an interface needs privileges. Without them those tests are skipped, and they
// say so. To run them:   sudo ./build/m19-pi-router-starter-OFF/test_tun
// They work in a network namespace of their own and never touch the network of your Pi.
#include <arpa/inet.h>
#include <fcntl.h>
#include <linux/if_tun.h>
#include <net/if.h>
#include <poll.h>
#include <sched.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstring>

#include "expect.hpp"
#include "nk/tun.hpp"

using namespace nk;

namespace {
// True if this process is in a private network namespace and may create interfaces there. The
// check does not use open_tun: a bug in open_tun must fail a test, not skip it.
bool allowed() {
  static const bool ok = [] {
    // With root the first call works. Many systems let everyone else do it in combination with a
    // private set of user ids.
    if (::unshare(CLONE_NEWNET) < 0 && ::unshare(CLONE_NEWUSER | CLONE_NEWNET) < 0) {
      std::cout << "  SKIP  no permission for a network namespace: run this program with sudo\n";
      return false;
    }
    const UniqueFd fd(::open("/dev/net/tun", O_RDWR | O_CLOEXEC));
    ifreq request{};
    std::strcpy(request.ifr_name, "probe0");
    request.ifr_flags = IFF_TUN | IFF_NO_PI;
    if (!fd || ::ioctl(fd.get(), TUNSETIFF, &request) < 0) {
      std::cout << "  SKIP  cannot create an interface (" << std::strerror(errno) << "): run this program with sudo\n";
      return false;
    }
    return true;
  }();
  return ok;
}

// The same as "ip addr add ADDRESS/24 dev NAME" and "ip link set NAME up".
void configure(const std::string& name, const char* address) {
  const UniqueFd s(::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0));
  ifreq r{};
  std::memcpy(r.ifr_name, name.data(), name.size());
  auto set = [&](unsigned long what, const char* value) {
    sockaddr_in a{};
    a.sin_family = AF_INET;
    ::inet_pton(AF_INET, value, &a.sin_addr);
    std::memcpy(&r.ifr_addr, &a, sizeof a);
    if (::ioctl(s.get(), what, &r) < 0) throw_errno("configure " + name);
  };
  set(SIOCSIFADDR, address);
  set(SIOCSIFNETMASK, "255.255.255.0");
  r.ifr_flags = IFF_UP;
  if (::ioctl(s.get(), SIOCSIFFLAGS, &r) < 0) throw_errno("switch on " + name);
}

std::optional<Bytes> next_packet(int fd) {
  pollfd p{fd, POLLIN, 0};
  if (::poll(&p, 1, 2000) <= 0) return std::nullopt;
  Bytes buffer(65536);
  const ssize_t n = ::read(fd, buffer.data(), buffer.size());
  if (n < 0) throw_errno("read from the interface");
  buffer.resize(static_cast<std::size_t>(n));
  return buffer;
}
}  // namespace

TEST_CASE("open_tun: refuses a name that does not fit, before it opens anything") {
  for (const char* name : {"sixteen-letters!", "a-name-that-is-much-too-long"}) {
    int code = 0;
    try { open_tun(name); }
    catch (const std::system_error& e) { code = e.code().value(); }
    expect(code == ENAMETOOLONG, std::string("open_tun(\"") + name + "\") gave error " + std::to_string(code) +
                                     " (" + std::strerror(code) + "), expected ENAMETOOLONG");
  }
}

TEST_CASE("open_tun: uses your name, or lets the kernel choose") {
  if (!allowed()) return;
  CHECK_EQ(open_tun("fifteen-letters").name, "fifteen-letters");
  const std::string tun = open_tun().name, tap = open_tun("", true).name;
  expect(tun.starts_with("tun"), "open_tun() reported the name '" + tun + "', expected tun0 or similar. Return the name from the ifreq, not the parameter.");
  expect(tap.starts_with("tap"), "open_tun(\"\", true) reported the name '" + tap + "', expected tap0 or similar");
}

TEST_CASE("open_tun: the interface lives exactly as long as the descriptor") {
  if (!allowed()) return;
  {
    const TunDevice tun = open_tun("lab0");
    expect(::if_nametoindex("lab0") != 0, "lab0 does not exist although its TunDevice does. Does the UniqueFd hold the descriptor?");
  }
  expect(::if_nametoindex("lab0") == 0, "lab0 still exists after its TunDevice is gone");
}

TEST_CASE("open_tun: a TUN carries IP packets with nothing in front") {
  if (!allowed()) return;
  const TunDevice tun = open_tun("lab0");
  configure(tun.name, "10.77.0.1");
  const UniqueFd s(::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0));
  sockaddr_in to{};
  to.sin_family = AF_INET;
  to.sin_port = htons(9);
  ::inet_pton(AF_INET, "10.77.0.2", &to.sin_addr);
  CHECK_EQ(::sendto(s.get(), "hello", 5, 0, reinterpret_cast<sockaddr*>(&to), sizeof to), 5);
  while (const auto packet = next_packet(tun.fd.get())) {
    expect(!packet->empty() && (*packet)[0] != 0, "the packet starts with " + hexdump(ByteView(*packet).first(std::min<std::size_t>(8, packet->size()))) +
                                   "        Those 4 extra bytes mean that IFF_NO_PI is missing.");
    if ((*packet)[0] >> 4 != 4) continue;   // the kernel's own IPv6 traffic
    CHECK_EQ(packet->size(), 20u + 8u + 5u);
    return;
  }
  expect(false, "sent a datagram through lab0, but nothing could be read within 2 seconds");
}

TEST_CASE("open_tun: a TAP carries Ethernet frames") {
  if (!allowed()) return;
  const TunDevice tap = open_tun("lab1", true);
  configure(tap.name, "10.78.0.1");
  const UniqueFd s(::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0));
  sockaddr_in to{};
  to.sin_family = AF_INET;
  to.sin_port = htons(9);
  ::inet_pton(AF_INET, "10.78.0.2", &to.sin_addr);
  CHECK_EQ(::sendto(s.get(), "x", 1, 0, reinterpret_cast<sockaddr*>(&to), sizeof to), 1);
  while (const auto frame = next_packet(tap.fd.get())) {
    ByteReader in(*frame);
    if (EthernetHeader::parse(in).ether_type == EthernetHeader::kArp) return;   // "who has 10.78.0.2?"
  }
  expect(false, "no ARP question came out of the TAP within 2 seconds. Did you pass IFF_TAP?");
}

TEST_MAIN()
