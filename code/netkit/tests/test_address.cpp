#include "nk/address.hpp"
#include "nktest.hpp"

TEST_CASE("resolve a numeric IPv4 address") {
  const auto list = nk::resolve("127.0.0.1", 8080, SOCK_STREAM);
  CHECK_EQ(list.size(), 1u);
  CHECK_EQ(list[0].family(), AF_INET);
  CHECK_EQ(list[0].port(), 8080);
  CHECK_EQ(list[0].to_string(), "127.0.0.1:8080");
  CHECK_EQ(list[0].length, socklen_t{sizeof(sockaddr_in)});
}

TEST_CASE("IPv6 addresses get brackets") {
  const auto list = nk::resolve("::1", 53, SOCK_DGRAM);
  CHECK_EQ(list[0].family(), AF_INET6);
  CHECK_EQ(list[0].port(), 53);
  CHECK_EQ(list[0].to_string(), "[::1]:53");
}

TEST_CASE("a name that cannot exist is an error") {
  CHECK_THROWS(nk::resolve("no such host!", 80, SOCK_STREAM), std::runtime_error);
}

TEST_CASE("an empty address prints something harmless") {
  const nk::SocketAddress empty;
  CHECK_EQ(empty.port(), 0);
  CHECK_EQ(empty.to_string(), "(unknown address)");
}

TEST_MAIN()
