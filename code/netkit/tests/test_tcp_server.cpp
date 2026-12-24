#include "nk/tcp_server.hpp"

#include <fcntl.h>

#include "nk/tcp.hpp"
#include "nktest.hpp"

TEST_CASE("port 0 gives a real port, and accept tells who called") {
  const nk::UniqueFd listener = nk::tcp_listen(0);
  const std::uint16_t port = nk::local_port(listener.get());
  CHECK(port != 0);
  const nk::UniqueFd client = nk::tcp_connect("localhost", port);
  const nk::Accepted accepted = nk::tcp_accept(listener.get());
  CHECK_EQ(accepted.peer.port(), nk::local_port(client.get()));
  CHECK_EQ(accepted.peer.to_string(), "127.0.0.1:" + std::to_string(accepted.peer.port()));
  CHECK(::fcntl(accepted.fd.get(), F_GETFD) & FD_CLOEXEC);
  CHECK(::fcntl(listener.get(), F_GETFD) & FD_CLOEXEC);
}

TEST_CASE("two servers cannot share a port") {
  const nk::UniqueFd first = nk::tcp_listen(0);
  CHECK_THROWS(nk::tcp_listen(nk::local_port(first.get())), std::system_error);
}

TEST_CASE("a server can restart at once on the same port") {
  std::uint16_t port = 0;
  nk::UniqueFd client;
  {
    const nk::UniqueFd listener = nk::tcp_listen(0);
    port = nk::local_port(listener.get());
    client = nk::tcp_connect("127.0.0.1", port);
    const nk::Accepted accepted = nk::tcp_accept(listener.get());
  }   // the server closes first, so its side ends in TIME_WAIT
  client.reset();
  CHECK(nk::tcp_listen(port));
}

TEST_CASE("errors are reported") {
  CHECK_THROWS(nk::tcp_accept(-1), std::system_error);
  CHECK_THROWS(nk::local_port(-1), std::system_error);
  CHECK_THROWS(nk::tcp_listen(0, "192.0.2.1"), std::system_error);   // not our address
}

TEST_MAIN()
