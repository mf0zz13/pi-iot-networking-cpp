// Tests for lab/…/include/nk/stream.hpp (TODO 1).
#include "nk/stream.hpp"

#include <array>
#include <system_error>

#include "certs.hpp"
using testcerts::check;
using testcerts::Sockets;

TEST_CASE("TODO 1: what one end writes, the other end reads") {
  Sockets sockets;
  nk::TcpStream client(std::move(sockets.client)), server(std::move(sockets.server));
  nk::Stream& out = client;   // through the interface, as a protocol would do it
  nk::Stream& in = server;
  std::array<std::uint8_t, 64> buffer;
  out.write_all(nk::as_bytes("21.5 C"));
  const std::size_t count = in.read_some(buffer);
  CHECK_EQ(nk::to_text(nk::ByteView(buffer).first(count)), "21.5 C");
}

TEST_CASE("TODO 1: read_some returns 0 when the peer has closed") {
  Sockets sockets;
  nk::TcpStream server(std::move(sockets.server));
  sockets.client.reset();
  std::array<std::uint8_t, 8> buffer;
  CHECK_EQ(server.read_some(buffer), 0u);
}

TEST_CASE("TODO 1: a timeout is system_error EAGAIN, as in module 07") {
  Sockets sockets;
  nk::set_io_timeout(sockets.server.get(), std::chrono::milliseconds(30));
  nk::TcpStream server(std::move(sockets.server));
  std::array<std::uint8_t, 8> buffer;
  try {
    server.read_some(buffer);
  } catch (const std::system_error& problem) {
    check(problem.code() == std::errc::resource_unavailable_try_again, "the error was not EAGAIN");
    return;
  }
  check(false, "nobody sent anything, but read_some() returned");
}

TEST_CASE("TODO 1: fd() is the socket, and a plain stream keeps nothing back") {
  Sockets sockets;
  const int number = sockets.client.get();
  const nk::TcpStream client(std::move(sockets.client));
  CHECK_EQ(client.fd(), number);
  CHECK(!client.has_pending());
}

TEST_MAIN()
