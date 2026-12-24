#include "nk/udp.hpp"

#include "nk/tcp_server.hpp"   // local_port works for every kind of socket
#include "nktest.hpp"

using namespace std::chrono_literals;

static nk::SocketAddress loopback(int fd) {
  return nk::resolve("127.0.0.1", nk::local_port(fd), SOCK_DGRAM).front();
}

TEST_CASE("a datagram arrives whole, and the answer finds its way back") {
  const nk::UniqueFd server = nk::udp_bind(0);
  const nk::UniqueFd client = nk::udp_socket();
  nk::udp_send(client.get(), loopback(server.get()), nk::as_bytes("ping"));
  const auto question = nk::udp_receive(server.get(), 2s);
  CHECK(question.has_value());
  CHECK_EQ(nk::to_text(question->data), "ping");
  nk::udp_send(server.get(), question->from, nk::as_bytes("pong"));
  const auto answer = nk::udp_receive(client.get(), 2s);
  CHECK_EQ(nk::to_text(answer->data), "pong");
  CHECK_EQ(answer->from.to_string(), loopback(server.get()).to_string());
}

TEST_CASE("silence ends in nullopt after the timeout") {
  const nk::UniqueFd fd = nk::udp_bind(0);
  const auto start = std::chrono::steady_clock::now();
  CHECK(!nk::udp_receive(fd.get(), 50ms));
  CHECK(std::chrono::steady_clock::now() - start >= 50ms);
  CHECK(!nk::udp_receive(fd.get(), 0ms));
  CHECK(!nk::udp_receive(fd.get(), -5ms));
}

TEST_CASE("empty datagrams are real, and long ones are cut at max_size") {
  const nk::UniqueFd fd = nk::udp_bind(0);
  nk::udp_send(fd.get(), loopback(fd.get()), nk::as_bytes(""));
  nk::udp_send(fd.get(), loopback(fd.get()), nk::as_bytes("abcdef"));
  nk::udp_send(fd.get(), loopback(fd.get()), nk::as_bytes("next"));
  CHECK(nk::udp_receive(fd.get(), 2s)->data.size() == 0);
  CHECK_EQ(nk::to_text(nk::udp_receive(fd.get(), 2s, 3)->data), "abc");
  CHECK_EQ(nk::to_text(nk::udp_receive(fd.get(), 2s)->data), "next");
}

TEST_CASE("errors are reported") {
  const nk::UniqueFd fd = nk::udp_bind(0);
  CHECK_THROWS(nk::udp_bind(nk::local_port(fd.get())), std::system_error);
  CHECK_THROWS(nk::udp_send(fd.get(), loopback(fd.get()), nk::Bytes(70'000)), std::system_error);
  CHECK_THROWS(nk::join_multicast(fd.get(), "not-an-address"), std::invalid_argument);
  CHECK_THROWS(nk::join_multicast(fd.get(), "10.0.0.1", "127.0.0.1"), std::system_error);
}

TEST_CASE("multicast over the loopback interface") {
  const nk::UniqueFd listener = nk::udp_bind(0, "0.0.0.0");
  nk::join_multicast(listener.get(), "239.255.42.42", "127.0.0.1");
  const auto group = nk::resolve("239.255.42.42", nk::local_port(listener.get()), SOCK_DGRAM).front();
  nk::udp_send(listener.get(), group, nk::as_bytes("anyone?"));
  const auto heard = nk::udp_receive(listener.get(), 2s);
  CHECK(heard.has_value());
  CHECK_EQ(nk::to_text(heard->data), "anyone?");
}

TEST_CASE("broadcast needs permission") {
  const nk::UniqueFd fd = nk::udp_socket();
  const auto everyone = nk::resolve("127.255.255.255", 9, SOCK_DGRAM).front();
  CHECK_THROWS(nk::udp_send(fd.get(), everyone, nk::as_bytes("x")), std::system_error);
  nk::enable_broadcast(fd.get());
  nk::udp_send(fd.get(), everyone, nk::as_bytes("x"));
}

TEST_MAIN()
