#include <nktest.hpp>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>

#include <functional>

#include "nk/log.hpp"
#include "nk/sd_notify.hpp"

using namespace nk;
using namespace std::chrono_literals;

namespace {
// Runs `body` with standard error going into a packet pipe: one read gives exactly one write().
// Returns the writes, separated by '|'.
std::string writes_of(const std::function<void()>& body) {
  int ends[2];
  if (::pipe2(ends, O_DIRECT) < 0) throw std::runtime_error("the test could not make a pipe");
  const int saved = ::dup(STDERR_FILENO);
  ::dup2(ends[1], STDERR_FILENO);
  ::close(ends[1]);
  std::exception_ptr problem;
  try { body(); } catch (...) { problem = std::current_exception(); }
  ::dup2(saved, STDERR_FILENO);
  ::close(saved);
  std::string text;
  char buffer[4096];
  for (ssize_t n; (n = ::read(ends[0], buffer, sizeof buffer)) > 0;)
    text.append(buffer, static_cast<std::size_t>(n)) += '|';
  ::close(ends[0]);
  if (problem) std::rethrow_exception(problem);
  return text;
}

// Plays the part of systemd: a datagram socket with a path, or an abstract name after '\0'.
UniqueFd listen_on(const std::string& name) {
  UniqueFd fd(::socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0));
  sockaddr_un address{};
  address.sun_family = AF_UNIX;
  std::memcpy(address.sun_path, name.data(), name.size());
  const std::size_t zero = name[0] == '\0' ? 0 : 1;
  if (::bind(fd.get(), reinterpret_cast<sockaddr*>(&address),
             static_cast<socklen_t>(offsetof(sockaddr_un, sun_path) + name.size() + zero)) < 0)
    throw std::runtime_error("the test could not bind its socket");
  return fd;
}

std::string receive(int fd) {
  pollfd p{fd, POLLIN, 0};
  if (::poll(&p, 1, 500) <= 0) return "(no message arrived)";
  char buffer[256];
  const ssize_t n = ::recv(fd, buffer, sizeof buffer, 0);
  return std::string(buffer, static_cast<std::size_t>(n));
}

void watchdog(const char* usec, const std::string& pid) {
  usec ? ::setenv("WATCHDOG_USEC", usec, 1) : ::unsetenv("WATCHDOG_USEC");
  pid.empty() ? ::unsetenv("WATCHDOG_PID") : ::setenv("WATCHDOG_PID", pid.c_str(), 1);
}
}  // namespace

TEST_CASE("log: a terminal gets the plain message, each line in one write()") {
  ::unsetenv("JOURNAL_STREAM");
  CHECK_EQ(writes_of([] { log(LogLevel::Warning, "hot"); }), "hot\n|");
}

TEST_CASE("log: with JOURNAL_STREAM set, the line starts with <level>") {
  ::setenv("JOURNAL_STREAM", "8:1234", 1);
  const std::string got = writes_of([] {
    log(LogLevel::Error, "a");
    log(LogLevel::Warning, "b");
    log(LogLevel::Info, "c");
  });
  ::unsetenv("JOURNAL_STREAM");
  CHECK_EQ(got, "<3>a\n|<4>b\n|<6>c\n|");
}

TEST_CASE("log: Debug is dropped by default, and set_log_level changes the limit") {
  const auto all = [] {
    for (const auto level : {LogLevel::Error, LogLevel::Warning, LogLevel::Info, LogLevel::Debug}) log(level, "x");
  };
  CHECK_EQ(writes_of(all), "x\n|x\n|x\n|");
  set_log_level(LogLevel::Debug);
  const std::string everything = writes_of(all);
  set_log_level(LogLevel::Error);
  const std::string errors = writes_of(all);
  set_log_level(LogLevel::Info);
  CHECK_EQ(everything, "x\n|x\n|x\n|x\n|");
  CHECK_EQ(errors, "x\n|");
}

TEST_CASE("log: a newline inside a message cannot fake a second line") {
  CHECK_EQ(writes_of([] { log(LogLevel::Info, "bad\r\n<3>fake"); }), "bad  <3>fake\n|");
}

TEST_CASE("sd_notify: without systemd it returns false and does not throw") {
  ::unsetenv("NOTIFY_SOCKET");
  CHECK(!sd_notify("READY=1"));
  for (const std::string& bad : {std::string(), std::string("@"), std::string("relative"), "/" + std::string(200, 'x'),
                                 std::string("/tmp/nobody-listens-here.sock"), std::string("@nk-nobody")}) {
    ::setenv("NOTIFY_SOCKET", bad.c_str(), 1);
    if (sd_notify("READY=1")) throw nktest::Failure{"sd_notify must return false for NOTIFY_SOCKET=\"" + bad + "\""};
  }
}

TEST_CASE("sd_notify: a socket that is a file") {
  const std::string path = "/tmp/nk_notify_" + std::to_string(::getpid());
  const UniqueFd systemd = listen_on(path);
  ::setenv("NOTIFY_SOCKET", path.c_str(), 1);
  bool sent = false;
  try { sent = sd_notify("READY=1\nSTATUS=ok"); } catch (...) { ::unlink(path.c_str()); throw; }
  ::unlink(path.c_str());
  CHECK(sent);
  CHECK_EQ(receive(systemd.get()), "READY=1\nSTATUS=ok");
}

TEST_CASE("sd_notify: an abstract socket, written with @ (is the address length exact?)") {
  const std::string name = "nk-notify-" + std::to_string(::getpid());
  const UniqueFd systemd = listen_on('\0' + name);
  ::setenv("NOTIFY_SOCKET", ("@" + name).c_str(), 1);
  CHECK(sd_notify("WATCHDOG=1"));
  CHECK_EQ(receive(systemd.get()), "WATCHDOG=1");
}

TEST_CASE("watchdog_interval: half of WATCHDOG_USEC, in milliseconds") {
  const std::string me = std::to_string(::getpid());
  watchdog("10000000", "");
  CHECK(watchdog_interval() == 5000ms);
  watchdog("10000000", me);
  CHECK(watchdog_interval() == 5000ms);
  watchdog("500", me);
  CHECK(watchdog_interval() == 1ms);  // never 0
}

TEST_CASE("watchdog_interval: nullopt when nobody watches this process") {
  const std::string me = std::to_string(::getpid());
  watchdog(nullptr, "");
  CHECK(!watchdog_interval());
  watchdog("10000000", "1");  // meant for process 1, not for us
  CHECK(!watchdog_interval());
  for (const char* bad : {"", "0", "-5", "10s"}) {
    watchdog(bad, me);
    if (watchdog_interval()) throw nktest::Failure{std::string("expected nullopt for WATCHDOG_USEC=\"") + bad + "\""};
  }
}

TEST_MAIN()
