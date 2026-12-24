#include "nk/nonblocking.hpp"

#include <array>

#include "nk/tcp.hpp"
#include "nk/tcp_server.hpp"
#include "nk/unique_fd.hpp"
#include "nktest.hpp"
using nk::IoStatus;

namespace {
struct Pair {
  nk::UniqueFd a, b;
  Pair() {
    int fds[2];
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds) < 0) nk::throw_errno("socketpair");
    a.reset(fds[0]);
    b.reset(fds[1]);
    nk::set_nonblocking(a.get());
  }
};
std::array<std::uint8_t, 4096> buffer;
}  // namespace

TEST_CASE("set_nonblocking keeps the other flags") {
  int fds[2];
  CHECK_EQ(::pipe(fds), 0);
  const nk::UniqueFd in(fds[0]), out(fds[1]);
  ::fcntl(out.get(), F_SETFL, O_APPEND);
  nk::set_nonblocking(out.get());
  const int flags = ::fcntl(out.get(), F_GETFL);
  CHECK(flags & O_NONBLOCK);
  CHECK(flags & O_APPEND);
  CHECK_THROWS(nk::set_nonblocking(-1), std::system_error);
}

TEST_CASE("read: nothing there, data, closed") {
  Pair pair;
  CHECK(nk::read_nonblocking(pair.a.get(), buffer).status == IoStatus::WouldBlock);
  nk::send_all(pair.b.get(), nk::as_bytes("hello"));
  const auto result = nk::read_nonblocking(pair.a.get(), buffer);
  CHECK(result.status == IoStatus::Ok);
  CHECK_EQ(result.count, 5u);
  pair.b.reset();
  CHECK(nk::read_nonblocking(pair.a.get(), buffer).status == IoStatus::Closed);
}

TEST_CASE("read works on a pipe and refuses an empty buffer") {
  int fds[2];
  CHECK_EQ(::pipe2(fds, O_NONBLOCK), 0);
  const nk::UniqueFd in(fds[0]), out(fds[1]);
  CHECK(nk::read_nonblocking(in.get(), buffer).status == IoStatus::WouldBlock);
  CHECK_THROWS(nk::read_nonblocking(in.get(), {}), std::invalid_argument);
}

TEST_CASE("write: partial when the socket is nearly full, then WouldBlock") {
  Pair pair;
  const nk::Bytes big(10'000'000);
  const auto first = nk::write_nonblocking(pair.a.get(), big);
  CHECK(first.status == IoStatus::Ok);
  CHECK(first.count > 0 && first.count < big.size());
  IoStatus status = IoStatus::Ok;
  while (status == IoStatus::Ok) status = nk::write_nonblocking(pair.a.get(), big).status;
  CHECK(status == IoStatus::WouldBlock);
}

TEST_CASE("writing to a closed peer is Closed, not SIGPIPE") {
  Pair pair;
  pair.b.reset();
  CHECK(nk::write_nonblocking(pair.a.get(), nk::as_bytes("x")).status == IoStatus::Closed);
}

TEST_CASE("a TCP reset is Closed, not an exception") {
  const nk::UniqueFd listener = nk::tcp_listen(0);
  nk::UniqueFd client = nk::tcp_connect("127.0.0.1", nk::local_port(listener.get()));
  const auto server = nk::tcp_accept(listener.get());
  nk::send_all(server.fd.get(), nk::as_bytes("never read"));
  pollfd waiter{client.get(), POLLIN, 0};
  ::poll(&waiter, 1, 1000);
  client.reset();   // closing with unread data sends a reset
  waiter = {server.fd.get(), POLLIN, 0};
  ::poll(&waiter, 1, 1000);
  nk::set_nonblocking(server.fd.get());
  CHECK(nk::read_nonblocking(server.fd.get(), buffer).status == IoStatus::Closed);
}

TEST_CASE("a bug in our own program is an exception") {
  CHECK_THROWS(nk::read_nonblocking(-1, buffer), std::system_error);
  CHECK_THROWS(nk::write_nonblocking(-1, nk::as_bytes("x")), std::system_error);
}

TEST_MAIN()
