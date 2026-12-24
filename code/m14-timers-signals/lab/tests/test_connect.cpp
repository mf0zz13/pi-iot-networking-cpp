// Tests for nk/connect.hpp (TODO 6 to 9). Everything stays inside this machine.
#include "nk/connect.hpp"

#include <dlfcn.h>
#include <sys/syscall.h>
#include <time.h>

#include <string_view>

#include "helpers.hpp"
#include "nk/tcp.hpp"

// ---- the kernel on a bad day -----------------------------------------------------------------
// This program has its own poll(), connect() and getaddrinfo(). They pass the work on to the real
// ones, but can play tricks first.
static struct BadDay {
  bool poll_interrupted = false;     // signals keep coming: no poll() lasts longer than 20 ms
  int poll_error = 0;                // not 0: poll() fails with this errno value
  bool connect_interrupted = false;  // a connect() that is in progress reports EINTR
  std::vector<std::string> homes{};  // the addresses of the name "many-homes"
} bad_day;

extern "C" int poll(pollfd* fds, nfds_t count, int timeout) {
  if (bad_day.poll_error != 0) {
    errno = bad_day.poll_error;
    return -1;
  }
  const bool cut = bad_day.poll_interrupted && (timeout < 0 || timeout > 20);
  const int wait = cut ? 20 : timeout;
  const timespec limit{wait / 1000, wait % 1000 * 1'000'000L};
  const auto result = static_cast<int>(::syscall(SYS_ppoll, fds, count, wait < 0 ? nullptr : &limit, nullptr, 0));
  if (result != 0 || !cut) return result;
  errno = EINTR;
  return -1;
}

extern "C" int connect(int fd, const sockaddr* address, socklen_t length) {
  const auto result = static_cast<int>(::syscall(SYS_connect, fd, address, length));
  if (result < 0 && errno == EINPROGRESS && bad_day.connect_interrupted) errno = EINTR;
  return result;
}

extern "C" int getaddrinfo(const char* name, const char* service, const addrinfo* hints, addrinfo** list) {
  static const auto real = reinterpret_cast<decltype(&getaddrinfo)>(::dlsym(RTLD_NEXT, "getaddrinfo"));
  if (name == nullptr || std::string_view(name) != "many-homes") return real(name, service, hints, list);
  addrinfo** end = list;
  for (const std::string& home : bad_day.homes) {
    const bool strange = home == "strange";
    const int code = real(strange ? "127.0.0.9" : home.c_str(), service, hints, end);
    if (code != 0) return code;
    if (strange) (*end)->ai_addr->sa_family = AF_MAX + 1;   // no computer has this family
    while (*end != nullptr) end = &(*end)->ai_next;
  }
  return 0;
}

static nk::SocketAddress loopback(std::uint16_t port) {
  return nk::resolve("127.0.0.1", port, SOCK_STREAM).front();
}
static nk::UniqueFd new_socket() {
  return nk::UniqueFd(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0));
}
static int option(int fd, int level, int name) {
  int value = 0;
  socklen_t size = sizeof value;
  if (::getsockopt(fd, level, name, &value, &size) < 0) nk::throw_errno("test: getsockopt");
  return value;
}

// A listener on 127.0.0.1, and one or two bad neighbours of it on the same port number.
struct ManyHomes {
  nk::UniqueFd good;
  std::vector<SilentPort> silent;
  std::vector<ClosedPort> closed;
  std::uint16_t port = 0;
  ManyHomes(std::vector<std::string> order, bool with_silent) {
    for (int attempt = 0; attempt < 20 && !good; ++attempt) {
      nk::UniqueFd candidate = nk::tcp_listen(0);
      port = nk::local_port(candidate.get());
      try {   // another program may use this number on one of the other addresses: then try again
        if (with_silent) silent.emplace_back("127.0.0.2", port);
        closed.emplace_back("127.0.0.3", port);
        good = std::move(candidate);
      } catch (const std::system_error&) {
        silent.clear();
      }
    }
    require(static_cast<bool>(good), "test problem: found no free port");
    bad_day.homes = std::move(order);
  }
};

// ---- wait_ready ------------------------------------------------------------------------------

TEST_CASE("TODO 6: wait_ready says true when there is something to read") {
  int ends[2];
  CHECK_EQ(::pipe(ends), 0);
  const nk::UniqueFd out(ends[0]), in(ends[1]);
  CHECK_EQ(::write(in.get(), "x", 1), 1);
  CHECK(nk::detail::wait_ready(out.get(), POLLIN, Clock::now() + 10s));
  require(nk::detail::wait_ready(out.get(), POLLIN, Clock::now() - 1s),
          "the deadline is over, but the data is there: look once before you give up");
}

TEST_CASE("TODO 6: wait_ready says false at the deadline, and not earlier") {
  int ends[2];
  CHECK_EQ(::pipe(ends), 0);
  const nk::UniqueFd out(ends[0]), in(ends[1]);
  const auto start = Clock::now();
  CHECK(!nk::detail::wait_ready(out.get(), POLLIN, start + 100ms));
  const auto waited = Clock::now() - start;
  require(waited >= 100ms, "gave up after " + ms(waited) + ", the deadline was at 100 ms");
}

TEST_CASE("TODO 6: signals interrupt poll() again and again: go on waiting, but keep the deadline") {
  int ends[2];
  CHECK_EQ(::pipe(ends), 0);
  const nk::UniqueFd out(ends[0]), in(ends[1]);
  const auto start = Clock::now();
  const Mischief today(bad_day, {.poll_interrupted = true});
  bool ready = true;
  const auto problem = problem_of([&] { ready = nk::detail::wait_ready(out.get(), POLLIN, start + 200ms); });
  const auto waited = Clock::now() - start;
  require(problem.code == 0, "EINTR is no failure, but wait_ready threw: " + problem.message);
  require(!ready, "nothing was readable, but wait_ready returned true");
  require(waited >= 200ms, "gave up after " + ms(waited) + ". EINTR means go round again, not time over");
}

TEST_CASE("TODO 6: any other failure of poll() is a system_error") {
  const Mischief today(bad_day, {.poll_error = ENOMEM});
  const auto problem = problem_of([] { nk::detail::wait_ready(0, POLLIN, Clock::now() + 1s); });
  CHECK_EQ(problem.code, ENOMEM);
}

// ---- connect_until ---------------------------------------------------------------------------

TEST_CASE("TODO 7: connect_until returns 0 when somebody listens") {
  const auto listener = nk::tcp_listen(0);
  const auto fd = new_socket();
  const int result = nk::detail::connect_until(fd.get(), loopback(nk::local_port(listener.get())), Clock::now() + 10s);
  require(result != EINPROGRESS, "returned EINPROGRESS. That is no failure: the kernel is still working on it, so wait");
  CHECK_EQ(result, 0);
}

TEST_CASE("TODO 7: a closed port gives ECONNREFUSED, long before the deadline") {
  const ClosedPort closed;
  const auto fd = new_socket();
  const auto start = Clock::now();
  const int result = nk::detail::connect_until(fd.get(), loopback(closed.port()), start + 25s);
  require(result != 0, "returned 0 although the port is closed. Writable only means that the attempt is over: ask SO_ERROR");
  CHECK_EQ(result, ECONNREFUSED);
  require(Clock::now() - start < 20s, "waited for the deadline although the answer came at once");
}

TEST_CASE("TODO 7: a silent port gives ETIMEDOUT at the deadline") {
  const SilentPort silent;
  const auto fd = new_socket();
  const auto start = Clock::now();
  CHECK_EQ(nk::detail::connect_until(fd.get(), loopback(silent.port()), start + 200ms), ETIMEDOUT);
  CHECK(Clock::now() - start >= 200ms);
}

TEST_CASE("TODO 7: connect() interrupted by a signal: the kernel goes on, so wait") {
  const auto listener = nk::tcp_listen(0);
  const auto fd = new_socket();
  const Mischief today(bad_day, {.connect_interrupted = true});
  const int result = nk::detail::connect_until(fd.get(), loopback(nk::local_port(listener.get())), Clock::now() + 10s);
  CHECK_EQ(result, 0);
}

// ---- tcp_connect_timeout ---------------------------------------------------------------------

TEST_CASE("TODO 8: connects, and the socket is an ordinary blocking one") {
  const auto listener = nk::tcp_listen(0);
  const auto fd = nk::tcp_connect_timeout("127.0.0.1", nk::local_port(listener.get()), 10s);
  CHECK(static_cast<bool>(fd));
  require((::fcntl(fd.get(), F_GETFL) & O_NONBLOCK) == 0, "the returned socket is still non-blocking");
  require((::fcntl(fd.get(), F_GETFD) & FD_CLOEXEC) != 0, "SOCK_CLOEXEC is missing");
  const auto visitor = nk::tcp_accept(listener.get());
  nk::send_all(fd.get(), nk::as_bytes("x"));
  std::uint8_t letter = 0;
  CHECK_EQ(nk::recv_some(visitor.fd.get(), std::span(&letter, 1)), 1u);
}

TEST_CASE("TODO 8: a refused connection: system_error with the real reason, and nothing left open") {
  const ClosedPort closed;
  const auto before = open_descriptors();
  const auto problem = problem_of([&] { nk::tcp_connect_timeout("127.0.0.1", closed.port(), 10s); });
  CHECK_EQ(problem.code, ECONNREFUSED);
  CHECK_EQ(problem.message, "connect to 127.0.0.1:" + std::to_string(closed.port()) + ": Connection refused");
  CHECK_EQ(open_descriptors(), before);
}

TEST_CASE("TODO 8: a silent address: ETIMEDOUT when the time is over") {
  const SilentPort silent;
  const auto start = Clock::now();
  CHECK_EQ(problem_of([&] { nk::tcp_connect_timeout("127.0.0.1", silent.port(), 300ms); }).code, ETIMEDOUT);
  const auto waited = Clock::now() - start;
  require(waited >= 300ms, "gave up after " + ms(waited) + " instead of 300 ms");
}

TEST_CASE("TODO 8: a name with a strange, a closed and a good address: the good one is found") {
  const ManyHomes homes({"strange", "127.0.0.3", "127.0.0.1"}, false);
  const auto fd = nk::tcp_connect_timeout("many-homes", homes.port, 10s);
  CHECK(static_cast<bool>(fd));
}

TEST_CASE("TODO 8: a silent first address does not use up the time of the second") {
  const ManyHomes homes({"127.0.0.2", "127.0.0.1"}, true);
  const auto start = Clock::now();
  const auto problem = problem_of([&] { nk::tcp_connect_timeout("many-homes", homes.port, 6s); });
  const auto waited = Clock::now() - start;
  require(problem.code == 0, "the second address works, but connecting failed: " + problem.message);
  require(waited < 5500ms, "two addresses and 6 seconds: the silent first one may use 3 of them, but it used " + ms(waited));
}

TEST_CASE("TODO 8: the limit is for all addresses together, not for each") {
  const SilentPort silent;
  bad_day.homes = {"127.0.0.1", "127.0.0.1", "127.0.0.1", "127.0.0.1"};
  const auto start = Clock::now();
  CHECK_EQ(problem_of([&] { nk::tcp_connect_timeout("many-homes", silent.port(), 2s); }).code, ETIMEDOUT);
  const auto waited = Clock::now() - start;
  require(waited >= 2s, "gave up after " + ms(waited) + " instead of 2 seconds");
  require(waited < 7s, "four silent addresses took " + ms(waited) + " although the limit was 2 seconds in total");
}

// ---- enable_keepalive ------------------------------------------------------------------------

TEST_CASE("TODO 9: enable_keepalive hands all four options to the kernel") {
  const auto fd = new_socket();
  nk::enable_keepalive(fd.get(), 11, 5, 2);
  CHECK_EQ(option(fd.get(), SOL_SOCKET, SO_KEEPALIVE), 1);
  CHECK_EQ(option(fd.get(), IPPROTO_TCP, TCP_KEEPIDLE), 11);
  CHECK_EQ(option(fd.get(), IPPROTO_TCP, TCP_KEEPINTVL), 5);
  CHECK_EQ(option(fd.get(), IPPROTO_TCP, TCP_KEEPCNT), 2);
}

int main() {
  const Watchdog watchdog("Is the socket created with SOCK_NONBLOCK? A blocking connect() waits more than two minutes.");
  return nktest::run_all();
}
