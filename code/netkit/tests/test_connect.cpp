#include "nk/connect.hpp"

#include <vector>

#include "nk/tcp.hpp"
#include "nk/tcp_server.hpp"
#include "nktest.hpp"
using namespace std::chrono_literals;

namespace {
int option(int fd, int level, int name) {
  int value = 0;
  socklen_t size = sizeof value;
  ::getsockopt(fd, level, name, &value, &size);
  return value;
}
}  // namespace

TEST_CASE("connects, and gives back a blocking socket") {
  const auto listener = nk::tcp_listen(0);
  const auto fd = nk::tcp_connect_timeout("localhost", nk::local_port(listener.get()), 2s);
  CHECK((::fcntl(fd.get(), F_GETFL) & O_NONBLOCK) == 0);
  const auto server = nk::tcp_accept(listener.get());
  nk::send_all(fd.get(), nk::as_bytes("x"));
  std::uint8_t buffer[4];
  CHECK_EQ(nk::recv_some(server.fd.get(), buffer), 1u);
}

TEST_CASE("a refused connection fails at once with the real reason") {
  std::uint16_t port = 0;
  { port = nk::local_port(nk::tcp_listen(0).get()); }
  const auto start = std::chrono::steady_clock::now();
  try {
    nk::tcp_connect_timeout("127.0.0.1", port, 5s);
    CHECK(false);
  } catch (const std::system_error& e) {
    CHECK_EQ(e.code().value(), ECONNREFUSED);
  }
  CHECK(std::chrono::steady_clock::now() - start < 1s);
}

TEST_CASE("a silent server gives ETIMEDOUT after the time limit") {
  // When the queue of a listening socket is full, Linux ignores new connection attempts. That
  // looks exactly like a host that does not answer, without leaving this machine.
  const auto listener = nk::tcp_listen(0, "127.0.0.1", 0);
  const auto port = nk::local_port(listener.get());
  std::vector<nk::UniqueFd> queue;
  bool timed_out = false;
  for (int i = 0; i < 5 && !timed_out; ++i) {
    const auto start = std::chrono::steady_clock::now();
    try {
      queue.push_back(nk::tcp_connect_timeout("127.0.0.1", port, 200ms));
    } catch (const std::system_error& e) {
      CHECK_EQ(e.code().value(), ETIMEDOUT);
      const auto waited = std::chrono::steady_clock::now() - start;
      CHECK(waited >= 200ms);
      CHECK(waited < 1s);
      timed_out = true;
    }
  }
  CHECK(timed_out);
}

TEST_CASE("wait_ready honours its deadline") {
  int fds[2];
  CHECK_EQ(::pipe(fds), 0);
  const nk::UniqueFd in(fds[0]), out(fds[1]);
  const auto start = std::chrono::steady_clock::now();
  CHECK(!nk::detail::wait_ready(in.get(), POLLIN, start + 30ms));
  CHECK(std::chrono::steady_clock::now() - start >= 30ms);
  CHECK(!nk::detail::wait_ready(in.get(), POLLIN, start));   // already over
  CHECK_EQ(::write(out.get(), "x", 1), 1);
  CHECK(nk::detail::wait_ready(in.get(), POLLIN, start));    // over, but there is data
}

TEST_CASE("keepalive options arrive in the kernel") {
  const auto listener = nk::tcp_listen(0);
  const auto fd = nk::tcp_connect_timeout("127.0.0.1", nk::local_port(listener.get()), 2s);
  nk::enable_keepalive(fd.get(), 11, 5, 2);
  CHECK_EQ(option(fd.get(), SOL_SOCKET, SO_KEEPALIVE), 1);
  CHECK_EQ(option(fd.get(), IPPROTO_TCP, TCP_KEEPIDLE), 11);
  CHECK_EQ(option(fd.get(), IPPROTO_TCP, TCP_KEEPINTVL), 5);
  CHECK_EQ(option(fd.get(), IPPROTO_TCP, TCP_KEEPCNT), 2);
}

TEST_MAIN()
