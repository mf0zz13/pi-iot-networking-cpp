// Tests for lab/…/include/nk/tcp_server.hpp (TODO 1 to 4).
#include "nk/tcp_server.hpp"

#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <csignal>

#include "nk/tcp.hpp"
#include "nktest.hpp"
#include "watchdog.hpp"

#define CHECK_MSG(cond, text) do { if (!(cond)) throw nktest::Failure{NKT_AT text}; } while (0)

TEST_CASE("TODO 1-2, 4: port 0 gives a listening socket with a real port") {
  const nk::UniqueFd listener = nk::tcp_listen(0);
  CHECK_MSG(listener, "tcp_listen must return a valid descriptor");
  CHECK_MSG(nk::local_port(listener.get()) != 0,
            "local_port returned 0: did you ask getsockname(), and call bind() before listen()?");
  int listening = 0;
  socklen_t size = sizeof listening;
  ::getsockopt(listener.get(), SOL_SOCKET, SO_ACCEPTCONN, &listening, &size);
  CHECK_MSG(listening == 1, "the socket is bound but not listening: call listen()");

  // Ask the kernel ourselves and compare, so that swapped bytes show up here and not as a
  // "Connection refused" somewhere else.
  nk::SocketAddress real;
  real.length = sizeof real.storage;
  ::getsockname(listener.get(), reinterpret_cast<sockaddr*>(&real.storage), &real.length);
  CHECK_MSG(nk::local_port(listener.get()) == real.port(),
            "TODO 4: local_port returned " + std::to_string(nk::local_port(listener.get())) +
                ", but the port is " + std::to_string(real.port()) + ": think of the byte order");
}

TEST_CASE("TODO 1-2: the default address is loopback only, and others are respected") {
  const auto bound_to = [](const nk::UniqueFd& fd) {
    nk::SocketAddress address;
    address.length = sizeof address.storage;
    ::getsockname(fd.get(), reinterpret_cast<sockaddr*>(&address.storage), &address.length);
    const std::string text = address.to_string();
    return text.substr(0, text.rfind(':'));
  };
  CHECK_EQ(bound_to(nk::tcp_listen(0)), "127.0.0.1");
  CHECK_EQ(bound_to(nk::tcp_listen(0, "0.0.0.0")), "0.0.0.0");
}

TEST_CASE("TODO 3: tcp_accept returns the conversation and tells who called") {
  const Watchdog watchdog("Does tcp_accept return as soon as accept4() has a client?");
  const nk::UniqueFd listener = nk::tcp_listen(0);
  const nk::UniqueFd client = nk::tcp_connect("127.0.0.1", nk::local_port(listener.get()));
  const nk::Accepted accepted = nk::tcp_accept(listener.get());
  CHECK_MSG(accepted.fd.get() != listener.get(), "the conversation needs its own descriptor");
  CHECK_EQ(accepted.peer.to_string(),
           "127.0.0.1:" + std::to_string(nk::local_port(client.get())));

  nk::send_all(client.get(), nk::as_bytes("x"));
  nk::set_io_timeout(accepted.fd.get(), std::chrono::seconds(5));
  std::uint8_t byte = 0;
  CHECK_EQ(nk::recv_some(accepted.fd.get(), std::span(&byte, 1)), std::size_t{1});
  CHECK_EQ(static_cast<char>(byte), 'x');
}

TEST_CASE("TODO 1, 3: both sockets are close-on-exec") {
  const Watchdog watchdog("tcp_accept hangs.");
  const nk::UniqueFd listener = nk::tcp_listen(0);
  const nk::UniqueFd client = nk::tcp_connect("127.0.0.1", nk::local_port(listener.get()));
  const nk::Accepted accepted = nk::tcp_accept(listener.get());
  CHECK_MSG(::fcntl(listener.get(), F_GETFD) & FD_CLOEXEC, "socket() needs SOCK_CLOEXEC");
  CHECK_MSG(::fcntl(accepted.fd.get(), F_GETFD) & FD_CLOEXEC, "use accept4() with SOCK_CLOEXEC");
}

TEST_CASE("TODO 1: a server can restart at once on the same port") {
  const Watchdog watchdog("tcp_accept hangs.");
  const nk::UniqueFd first = nk::tcp_listen(0);
  const std::uint16_t port = nk::local_port(first.get());
  {
    nk::UniqueFd listener = nk::tcp_listen(0);
    const std::uint16_t other = nk::local_port(listener.get());
    nk::UniqueFd client = nk::tcp_connect("127.0.0.1", other);
    nk::Accepted accepted = nk::tcp_accept(listener.get());
    accepted.fd.reset();   // the server hangs up first, so TIME_WAIT is on its side
    client.reset();
    listener.reset();
    try {
      CHECK(nk::tcp_listen(other));
    } catch (const std::system_error& e) {
      throw nktest::Failure{NKT_AT "restarting failed (" + std::string(e.what()) +
                            "): set SO_REUSEADDR before bind()"};
    }
  }
  // …but a port that somebody is listening on is still refused.
  CHECK_THROWS(nk::tcp_listen(port), std::system_error);
}

extern "C" void ignore_signal(int) {}

TEST_CASE("TODO 3: a signal does not make tcp_accept fail") {
  const Watchdog watchdog("tcp_accept never saw the client. Is local_port right?");
  const nk::UniqueFd listener = nk::tcp_listen(0);
  const std::uint16_t port = nk::local_port(listener.get());
  struct sigaction action{};
  action.sa_handler = ignore_signal;   // no SA_RESTART: accept4() will return EINTR
  ::sigaction(SIGUSR1, &action, nullptr);

  const pid_t parent = ::getpid();
  const pid_t child = ::fork();
  if (child == 0) {   // a second process: first interrupt the server, then visit it
    ::usleep(100'000);
    ::kill(parent, SIGUSR1);
    ::usleep(100'000);
    try {
      const nk::UniqueFd visitor = nk::tcp_connect("127.0.0.1", port);
      ::usleep(100'000);
    } catch (...) {
    }
    ::_exit(0);
  }
  std::string problem;
  try {
    nk::tcp_accept(listener.get());
  } catch (const std::exception& e) {
    problem = e.what();
  }
  ::waitpid(child, nullptr, 0);
  CHECK_MSG(problem.empty(), "tcp_accept threw \"" + problem + "\": on EINTR, try again");
}

TEST_CASE("TODO 1-4: errors become exceptions") {
  const Watchdog watchdog("Does tcp_accept try again after every error? Only EINTR and ECONNABORTED deserve that.");
  CHECK_THROWS(nk::tcp_accept(-1), std::system_error);
  CHECK_THROWS(nk::local_port(-1), std::system_error);
  CHECK_THROWS(nk::tcp_listen(0, "192.0.2.1"), std::system_error);   // not an address of this machine
}

TEST_MAIN()
