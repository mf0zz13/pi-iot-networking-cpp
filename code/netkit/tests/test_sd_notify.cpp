#include <nktest.hpp>
#include <poll.h>

#include "nk/sd_notify.hpp"

using namespace nk;
using namespace std::chrono_literals;

namespace {
// Plays the part of systemd: a datagram socket with a path or abstract name.
UniqueFd listen_on(const std::string& name) {
  UniqueFd fd(::socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0));
  sockaddr_un a{};
  a.sun_family = AF_UNIX;
  std::memcpy(a.sun_path, name.data(), name.size());
  const auto extra = name[0] == '\0' ? 0 : 1;
  if (::bind(fd.get(), reinterpret_cast<sockaddr*>(&a),
             static_cast<socklen_t>(offsetof(sockaddr_un, sun_path) + name.size() + extra)) < 0)
    throw std::system_error(errno, std::generic_category(), "bind");
  return fd;
}

std::string receive(int fd) {
  pollfd p{fd, POLLIN, 0};
  if (::poll(&p, 1, 1000) <= 0) return "(nothing)";
  char buffer[256];
  const ssize_t n = ::recv(fd, buffer, sizeof buffer, 0);
  return std::string(buffer, static_cast<std::size_t>(n));
}

void watchdog(const char* usec, const std::string& pid) {
  usec ? ::setenv("WATCHDOG_USEC", usec, 1) : ::unsetenv("WATCHDOG_USEC");
  pid.empty() ? ::unsetenv("WATCHDOG_PID") : ::setenv("WATCHDOG_PID", pid.c_str(), 1);
}
}  // namespace

TEST_CASE("no systemd: false, and no exception") {
  ::unsetenv("NOTIFY_SOCKET");
  CHECK(!sd_notify("READY=1"));
  for (const std::string& bad : {std::string(), std::string("@"), std::string("relative"), "/" + std::string(200, 'x'),
                                 std::string("/tmp/nobody-listens-here.sock"), std::string("@nk-nobody")}) {
    ::setenv("NOTIFY_SOCKET", bad.c_str(), 1);
    CHECK(!sd_notify("READY=1"));
  }
}

TEST_CASE("a socket in the file system") {
  const std::string path = "/tmp/nk_notify_" + std::to_string(::getpid());
  const UniqueFd systemd = listen_on(path);
  ::setenv("NOTIFY_SOCKET", path.c_str(), 1);
  const bool sent = sd_notify("READY=1\nSTATUS=ok");
  ::unlink(path.c_str());
  CHECK(sent);
  CHECK_EQ(receive(systemd.get()), "READY=1\nSTATUS=ok");
}

TEST_CASE("an abstract socket") {
  const std::string name = "nk-notify-" + std::to_string(::getpid());
  const UniqueFd systemd = listen_on('\0' + name);
  ::setenv("NOTIFY_SOCKET", ("@" + name).c_str(), 1);
  CHECK(sd_notify("WATCHDOG=1"));
  CHECK_EQ(receive(systemd.get()), "WATCHDOG=1");
}

TEST_CASE("watchdog_interval is half of WATCHDOG_USEC") {
  const std::string me = std::to_string(::getpid());
  watchdog(nullptr, "");       CHECK(!watchdog_interval());
  watchdog("10000000", "");    CHECK(watchdog_interval() == 5000ms);
  watchdog("10000000", me);    CHECK(watchdog_interval() == 5000ms);
  watchdog("10000000", "1");   CHECK(!watchdog_interval());
  watchdog("10000000", "x");   CHECK(!watchdog_interval());
  watchdog("500", me);         CHECK(watchdog_interval() == 1ms);
  for (const char* bad : {"", "0", "-5", "10s"}) { watchdog(bad, me); CHECK(!watchdog_interval()); }
}

TEST_MAIN()
