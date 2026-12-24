#include <array>

#include "helpers.hpp"
#include "nk/nonblocking.hpp"
using nk::IoStatus;

namespace {
std::array<std::uint8_t, 4096> buffer;

// Made non-blocking without your set_nonblocking(), so that TODO 2 is tested on its own.
struct Pair {
  nk::UniqueFd ours, theirs;
  Pair() {
    int fds[2];
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0, fds) < 0) nk::throw_errno("socketpair");
    ours.reset(fds[0]);
    theirs.reset(fds[1]);
  }
};
}  // namespace

TEST_CASE("TODO 1: set_nonblocking adds O_NONBLOCK and keeps the other flags") {
  int fds[2];
  CHECK_EQ(::pipe(fds), 0);
  const nk::UniqueFd in(fds[0]), out(fds[1]);
  CHECK_EQ(::fcntl(out.get(), F_SETFL, O_APPEND), 0);
  nk::set_nonblocking(out.get());
  const int flags = ::fcntl(out.get(), F_GETFL);
  require((flags & O_NONBLOCK) != 0, "the descriptor is still blocking");
  require((flags & O_APPEND) != 0, "O_APPEND was set before and is gone now: add your bit to the old flags");
}

TEST_CASE("TODO 1: a bad descriptor is a system_error") {
  CHECK_THROWS(nk::set_nonblocking(-1), std::system_error);
}

TEST_CASE("TODO 2: nothing there is WouldBlock, data is Ok, a hang-up is Closed") {
  Pair pair;
  require(nk::read_nonblocking(pair.ours.get(), buffer).status == IoStatus::WouldBlock,
          "reading an empty, open socket should give WouldBlock");
  nk::send_all(pair.theirs.get(), nk::as_bytes("hello"));
  const nk::IoResult result = nk::read_nonblocking(pair.ours.get(), buffer);
  require(result.status == IoStatus::Ok, "five bytes were waiting, so the status should be Ok");
  CHECK_EQ(result.count, 5u);
  CHECK_EQ(nk::to_text(nk::ByteView(buffer).first(5)), "hello");
  pair.theirs.reset();
  const nk::IoResult end = nk::read_nonblocking(pair.ours.get(), buffer);
  require(end.status == IoStatus::Closed, "read() returned 0, so the status should be Closed");
  CHECK_EQ(end.count, 0u);
}

TEST_CASE("TODO 2: a connection reset is Closed, not an exception") {
  TcpPair tcp;
  nk::send_all(tcp.server.get(), nk::as_bytes("never read"));
  pollfd waiter{tcp.client.get(), POLLIN, 0};
  ::poll(&waiter, 1, 1000);
  tcp.client.reset();   // closing with unread data sends a reset
  waiter = {tcp.server.get(), POLLIN, 0};
  ::poll(&waiter, 1, 1000);
  require(nk::read_nonblocking(tcp.server.get(), buffer).status == IoStatus::Closed,
          "ECONNRESET should become Closed: let detail::io_failure() decide");
}

TEST_CASE("TODO 2: a bug in our own program is an exception, an empty buffer too") {
  CHECK_THROWS(nk::read_nonblocking(-1, buffer), std::system_error);
  Pair pair;
  CHECK_THROWS(nk::read_nonblocking(pair.ours.get(), {}), std::invalid_argument);
}

TEST_CASE("given: write_nonblocking may take a part, then says WouldBlock") {
  Pair pair;
  const nk::Bytes big(10'000'000);
  const nk::IoResult first = nk::write_nonblocking(pair.ours.get(), big);
  CHECK(first.status == IoStatus::Ok);
  CHECK(first.count > 0 && first.count < big.size());
  IoStatus status = IoStatus::Ok;
  while (status == IoStatus::Ok) status = nk::write_nonblocking(pair.ours.get(), big).status;
  CHECK(status == IoStatus::WouldBlock);
}

TEST_MAIN()
