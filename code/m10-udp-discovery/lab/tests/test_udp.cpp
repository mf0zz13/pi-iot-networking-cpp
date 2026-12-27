// Tests for nk/udp.hpp (TODO 1 to 4). Everything stays inside this machine.
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <string>

#include "nk/tcp_server.hpp"   // local_port works for every kind of socket
#include "nk/udp.hpp"
#include "watchdog.hpp"

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

static nk::SocketAddress address_of(int fd) {
  return nk::resolve("127.0.0.1", nk::local_port(fd), SOCK_DGRAM).front();
}

// udp_receive with a readable failure instead of a crash when nothing came.
static nk::Datagram expect_datagram(int fd, const std::string& what, std::size_t max_size = 2048) {
  auto datagram = nk::udp_receive(fd, 2s, max_size);
  if (!datagram) throw nktest::Failure{"udp_receive returned nullopt, but " + what + " was waiting"};
  return *datagram;
}

TEST_CASE("TODO 1: udp_bind opens a socket on the address it was given") {
  const nk::UniqueFd fd = nk::udp_bind(0);
  CHECK(fd.get() >= 0);
  nk::SocketAddress own;
  own.length = sizeof own.storage;
  CHECK_EQ(::getsockname(fd.get(), reinterpret_cast<sockaddr*>(&own.storage), &own.length), 0);
  CHECK(own.port() != 0);
  CHECK_EQ(own.to_string(), "127.0.0.1:" + std::to_string(own.port()));
}

TEST_CASE("TODO 1: a port that is taken is an error, and the message names it") {
  const nk::UniqueFd fd = nk::udp_bind(0);
  const std::uint16_t port = nk::local_port(fd.get());
  std::string message = "(no exception: did you set SO_REUSEADDR, or not check bind?)";
  try {
    const nk::UniqueFd second = nk::udp_bind(port);
  } catch (const std::system_error& e) {
    message = e.what();
  }
  if (message.find(std::to_string(port)) == std::string::npos) {
    throw nktest::Failure{"expected a system_error that contains the port " + std::to_string(port) +
                          ", got: " + message};
  }
}

TEST_CASE("TODO 2 and 3: a datagram arrives whole, and the answer finds its way back") {
  const nk::UniqueFd server = nk::udp_bind(0);
  const nk::UniqueFd client = nk::udp_socket();
  nk::udp_send(client.get(), address_of(server.get()), nk::as_bytes("ping"));
  const nk::Datagram question = expect_datagram(server.get(), "\"ping\"");
  CHECK_EQ(nk::to_text(question.data), "ping");
  CHECK_EQ(question.from.to_string(), address_of(client.get()).to_string());
  nk::udp_send(server.get(), question.from, nk::as_bytes("pong"));
  const nk::Datagram answer = expect_datagram(client.get(), "\"pong\"");
  CHECK_EQ(nk::to_text(answer.data), "pong");
}

TEST_CASE("TODO 2: a datagram that is too big is an error") {
  const nk::UniqueFd fd = nk::udp_bind(0);
  CHECK_THROWS(nk::udp_send(fd.get(), address_of(fd.get()), nk::Bytes(65508)), std::system_error);
}

TEST_CASE("TODO 3: three messages stay three messages, and an empty one is a message") {
  const nk::UniqueFd fd = nk::udp_bind(0);
  for (const char* text : {"red on", "", "yellow on"}) {
    nk::udp_send(fd.get(), address_of(fd.get()), nk::as_bytes(text));
  }
  CHECK_EQ(nk::to_text(expect_datagram(fd.get(), "\"red on\"").data), "red on");
  CHECK_EQ(expect_datagram(fd.get(), "an empty datagram").data.size(), std::size_t{0});
  CHECK_EQ(nk::to_text(expect_datagram(fd.get(), "\"yellow on\"").data), "yellow on");
}

TEST_CASE("TODO 3: max_size cuts a long datagram, and the rest does not come back") {
  const nk::UniqueFd fd = nk::udp_bind(0);
  nk::udp_send(fd.get(), address_of(fd.get()), nk::as_bytes("abcdef"));
  nk::udp_send(fd.get(), address_of(fd.get()), nk::as_bytes("next"));
  CHECK_EQ(nk::to_text(expect_datagram(fd.get(), "\"abcdef\"", 3).data), "abc");
  CHECK_EQ(nk::to_text(expect_datagram(fd.get(), "\"next\"").data), "next");
}

TEST_CASE("TODO 3: silence gives nullopt, and not before the time is up") {
  const nk::UniqueFd fd = nk::udp_bind(0);
  const auto start = Clock::now();
  CHECK(!nk::udp_receive(fd.get(), 100ms).has_value());
  const auto waited = Clock::now() - start;
  CHECK(waited >= 100ms);
  CHECK(waited < 1500ms);
}

TEST_CASE("TODO 3: a timeout of zero or less only looks") {
  const nk::UniqueFd fd = nk::udp_bind(0);
  CHECK(!nk::udp_receive(fd.get(), 0ms).has_value());
  CHECK(!nk::udp_receive(fd.get(), -5ms).has_value());
  nk::udp_send(fd.get(), address_of(fd.get()), nk::as_bytes("x"));
  CHECK(nk::udp_receive(fd.get(), 0ms).has_value());
  // The other end of the range (given): poll() cannot count this far.
  CHECK_THROWS(nk::udp_receive(fd.get(), std::chrono::milliseconds(4'294'967'297)), std::invalid_argument);
}

TEST_CASE("TODO 3: signals neither end the wait nor make it longer") {
  // A timer interrupts poll() every 20 ms. Each interruption shows up as EINTR.
  struct sigaction action {};
  action.sa_handler = [](int) {};
  ::sigaction(SIGVTALRM, &action, nullptr);
  const nk::UniqueFd fd = nk::udp_bind(0);
  const pid_t target = ::getpid();
  const pid_t child = ::fork();
  if (child < 0) nk::throw_errno("fork");   // and never kill(-1, ...): that means "every process"
  if (child == 0) {
    for (int i = 0; i < 100; ++i) {
      ::usleep(20'000);
      ::kill(target, SIGVTALRM);
    }
    ::_exit(0);
  }
  const auto start = Clock::now();
  std::string problem;
  bool got_something = false;
  try {
    got_something = nk::udp_receive(fd.get(), 200ms).has_value();
  } catch (const std::exception& e) {
    problem = e.what();
  }
  const auto waited = Clock::now() - start;
  ::kill(child, SIGKILL);
  ::waitpid(child, nullptr, 0);
  CHECK_EQ(problem, "");
  CHECK(!got_something);
  CHECK(waited >= 200ms);
  CHECK(waited < 1200ms);   // longer: each interruption started the full wait again
}

TEST_CASE("TODO 4: a member of a group receives what is sent to the group") {
  const nk::UniqueFd listener = nk::udp_bind(0, "0.0.0.0");
  nk::join_multicast(listener.get(), "239.255.42.42", "127.0.0.1");
  // The sender joins as well, because joining also chooses the interface for sending.
  const nk::UniqueFd sender = nk::udp_socket();
  nk::join_multicast(sender.get(), "239.255.42.42", "127.0.0.1");
  const auto group = nk::resolve("239.255.42.42", nk::local_port(listener.get()), SOCK_DGRAM).front();
  nk::udp_send(sender.get(), group, nk::as_bytes("anyone?"));
  const nk::Datagram heard = expect_datagram(listener.get(), "a datagram to the group");
  CHECK_EQ(nk::to_text(heard.data), "anyone?");
  // Wrong here? Then IP_MULTICAST_IF is missing and the datagram left through another interface.
  CHECK_EQ(heard.from.to_string(), "127.0.0.1:" + std::to_string(nk::local_port(sender.get())));
}

TEST_CASE("TODO 4: a wrong group is refused") {
  const nk::UniqueFd fd = nk::udp_socket();
  CHECK_THROWS(nk::join_multicast(fd.get(), "not-an-address"), std::invalid_argument);
  CHECK_THROWS(nk::join_multicast(fd.get(), "10.0.0.1", "127.0.0.1"), std::system_error);
}

int main() { return run_with_time_limit(25); }
