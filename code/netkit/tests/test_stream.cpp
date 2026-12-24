#include "nk/stream.hpp"

#include <sys/socket.h>

#include <array>
#include <memory>

#include "nktest.hpp"

namespace {
struct Pair {
  std::unique_ptr<nk::Stream> a;   // through the interface, as a protocol would use it
  nk::UniqueFd b;
  Pair() {
    int fds[2];
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds) < 0) nk::throw_errno("socketpair");
    a = std::make_unique<nk::TcpStream>(nk::UniqueFd(fds[0]));
    b.reset(fds[1]);
  }
};
std::array<std::uint8_t, 100> buffer;
}  // namespace

TEST_CASE("a TcpStream reads and writes") {
  Pair pair;
  CHECK(pair.a->fd() >= 0);
  CHECK(!pair.a->has_pending());
  pair.a->write_all(nk::as_bytes("ping"));
  CHECK_EQ(nk::recv_some(pair.b.get(), buffer), 4u);
  nk::send_all(pair.b.get(), nk::as_bytes("pong!"));
  CHECK_EQ(pair.a->read_some(buffer), 5u);
  pair.b.reset();
  CHECK_EQ(pair.a->read_some(buffer), 0u);
}

TEST_CASE("destroying the stream closes the socket") {
  Pair pair;
  pair.a.reset();
  CHECK_EQ(nk::recv_some(pair.b.get(), buffer), 0u);
}

TEST_CASE("a timeout is EAGAIN") {
  Pair pair;
  nk::set_io_timeout(pair.a->fd(), std::chrono::milliseconds(20));
  try {
    pair.a->read_some(buffer);
    CHECK(false);
  } catch (const std::system_error& e) {
    CHECK(e.code() == std::errc::resource_unavailable_try_again);
  }
}

TEST_MAIN()
