#include <arpa/inet.h>
#include <nktest.hpp>
#include <poll.h>
#include <sched.h>
#include <sys/socket.h>

#include "nk/packet.hpp"
#include "nk/tun.hpp"

using namespace nk;

namespace {
// A private network namespace, so that the test cannot disturb this machine's own interfaces.
// Returns false (after saying why) where that is not allowed.
bool ready() {
  static const bool ok = [] {
    if (::unshare(CLONE_NEWNET) < 0) {
      std::cout << "  SKIP  needs root to make a network namespace: " << std::strerror(errno) << "\n";
      return false;
    }
    try { open_tun(); }
    catch (const std::system_error& e) {
      std::cout << "  SKIP  no tun device here: " << e.what() << "\n";
      return false;
    }
    return true;
  }();
  return ok;
}

// What `ip addr add … ; ip link set … up` do, so the test does not depend on the ip command.
void configure(const std::string& name, const char* address) {
  const UniqueFd s(::socket(AF_INET, SOCK_DGRAM, 0));
  ifreq r{};
  std::memcpy(r.ifr_name, name.data(), name.size());
  auto set = [&](unsigned long request, const char* value) {
    sockaddr_in a{};
    a.sin_family = AF_INET;
    ::inet_pton(AF_INET, value, &a.sin_addr);
    std::memcpy(&r.ifr_addr, &a, sizeof a);
    if (::ioctl(s.get(), request, &r) < 0) throw_errno("configure interface");
  };
  set(SIOCSIFADDR, address);
  set(SIOCSIFNETMASK, "255.255.255.0");
  r.ifr_flags = IFF_UP | IFF_RUNNING;
  if (::ioctl(s.get(), SIOCSIFFLAGS, &r) < 0) throw_errno("bring interface up");
}

std::optional<Bytes> read_packet(int fd) {
  pollfd p{fd, POLLIN, 0};
  if (::poll(&p, 1, 2000) <= 0) return std::nullopt;
  Bytes buffer(65536);
  const ssize_t n = ::read(fd, buffer.data(), buffer.size());
  if (n < 0) throw_errno("read tun");
  buffer.resize(static_cast<std::size_t>(n));
  return buffer;
}
}  // namespace

TEST_CASE("open_tun refuses a name that does not fit") {
  CHECK_THROWS(open_tun("a-name-that-is-too-long"), std::system_error);
  CHECK_THROWS(open_tun("sixteen-letters!"), std::system_error);
}

TEST_CASE("open_tun uses our name or chooses one") {
  if (!ready()) return;
  CHECK_EQ(open_tun("nktest0").name, "nktest0");
  CHECK_EQ(open_tun("fifteen-letters").name, "fifteen-letters");
  CHECK(open_tun().name.starts_with("tun"));
  CHECK(open_tun("", true).name.starts_with("tap"));
  CHECK_EQ(::if_nametoindex("nktest0"), 0u);  // gone when the descriptor closed
}

TEST_CASE("the kernel answers a ping that we write into the tun") {
  if (!ready()) return;
  const TunDevice tun = open_tun("nktest0");
  configure(tun.name, "10.77.0.1");
  // We play the part of 10.77.0.2.
  const Bytes icmp = build_icmp_echo(5, 6, as_bytes("ping!"));
  auto build = [&](std::uint16_t checksum) {
    return ByteWriter().u8(0x45).u8(0).u16(static_cast<std::uint16_t>(20 + icmp.size())).u32(0)
        .u8(64).u8(1).u16(checksum).u32(0x0A4D0002).u32(0x0A4D0001).take();
  };
  const Bytes packet = ByteWriter().bytes(build(internet_checksum(build(0)))).bytes(icmp).take();
  CHECK_EQ(::write(tun.fd.get(), packet.data(), packet.size()), static_cast<ssize_t>(packet.size()));
  while (const auto reply = read_packet(tun.fd.get())) {
    if ((*reply)[0] >> 4 != 4) continue;  // IPv6 housekeeping
    ByteReader in(*reply);                // no extra bytes in front: IFF_NO_PI works
    const auto ip = Ipv4Header::parse(in);
    CHECK_EQ(ip.src.to_string(), "10.77.0.1");
    CHECK_EQ(int(IcmpHeader::parse(in).type), 0);
    CHECK_EQ(to_text(in.bytes(in.remaining())), "ping!");
    return;
  }
  CHECK(!"a reply within 2 seconds");
}

TEST_CASE("a tap delivers Ethernet frames") {
  if (!ready()) return;
  const TunDevice tap = open_tun("nktap0", true);
  configure(tap.name, "10.78.0.1");
  const UniqueFd s(::socket(AF_INET, SOCK_DGRAM, 0));
  sockaddr_in to{};
  to.sin_family = AF_INET;
  to.sin_port = htons(9);
  ::inet_pton(AF_INET, "10.78.0.2", &to.sin_addr);
  CHECK_EQ(::sendto(s.get(), "x", 1, 0, reinterpret_cast<sockaddr*>(&to), sizeof to), 1);
  while (const auto frame = read_packet(tap.fd.get())) {
    const std::string line = describe_frame(*frame);
    if (!line.starts_with("ARP")) continue;
    CHECK(line.ends_with("> ff:ff:ff:ff:ff:ff"));  // "who has 10.78.0.2?" goes to everyone
    return;
  }
  CHECK(!"an ARP request within 2 seconds");
}

TEST_MAIN()
