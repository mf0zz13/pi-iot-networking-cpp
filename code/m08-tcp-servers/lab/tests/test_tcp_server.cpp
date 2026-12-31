// Tests for lab/…/include/nk/tcp_server.hpp (TODO 1 to 4). Everything stays inside this machine.
#include "nk/tcp_server.hpp"

#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <csignal>
#include <cstring>
#include <filesystem>
#include <functional>
#include <iterator>

#include "bad_day.hpp"
#include "nk/tcp.hpp"
#include "nktest.hpp"
#include "watchdog.hpp"

// ---- helpers ---------------------------------------------------------------------------------

static void expect(bool good, const std::string& otherwise) {
  if (!good) throw nktest::Failure{otherwise};
}

// The port according to the kernel, so that these tests do not have to trust local_port().
static nk::SocketAddress kernel_says(int fd) {
  nk::SocketAddress address;
  address.length = sizeof address.storage;
  if (::getsockname(fd, reinterpret_cast<sockaddr*>(&address.storage), &address.length) != 0) {
    nk::throw_errno("test: getsockname");
  }
  return address;
}

static nk::UniqueFd visit(const nk::UniqueFd& listener) {
  return nk::tcp_connect("127.0.0.1", kernel_says(listener.get()).port());
}

// The action must throw a std::system_error with exactly this errno value and this text in front.
static void expect_error(int code, const std::string& what, const std::function<void()>& action) {
  const std::string wanted = what + ": " + std::strerror(code);
  std::string got = "no exception";
  try {
    action();
  } catch (const std::system_error& e) {
    if (e.code().value() == code && e.what() == wanted) return;
    got = "\"" + std::string(e.what()) + "\"";
  }
  throw nktest::Failure{"expected a system_error \"" + wanted + "\",\n        but got " + got};
}

static std::size_t open_descriptors() {
  const std::filesystem::directory_iterator all("/proc/self/fd");
  return static_cast<std::size_t>(std::distance(begin(all), end(all)));
}

// ---- tcp_listen ------------------------------------------------------------------------------

TEST_CASE("TODO 1-2: port 0 gives a listening socket with a real port") {
  const nk::UniqueFd listener = nk::tcp_listen(0);
  expect(static_cast<bool>(listener), "tcp_listen must return a valid descriptor");
  int listening = 0;
  socklen_t size = sizeof listening;
  ::getsockopt(listener.get(), SOL_SOCKET, SO_ACCEPTCONN, &listening, &size);
  expect(listening == 1, "the socket is not listening: who calls it gets \"Connection refused\". Call listen()");
}

TEST_CASE("TODO 1-2: the default address is 127.0.0.1, and others are respected") {
  const auto bound_to = [](const nk::UniqueFd& fd) {
    const std::string text = kernel_says(fd.get()).to_string();
    return text.substr(0, text.rfind(':'));
  };
  CHECK_EQ(bound_to(nk::tcp_listen(0)), "127.0.0.1");
  CHECK_EQ(bound_to(nk::tcp_listen(0, "0.0.0.0")), "0.0.0.0");
  CHECK_EQ(bound_to(nk::tcp_listen(0, "127.0.0.2")), "127.0.0.2");
}

TEST_CASE("TODO 1: the socket gets the family of its address. If socket() or the option fails, it is reported") {
  {
    const Today today({.socket_errno = EAFNOSUPPORT});   // so it works on a Pi without IPv6, too
    expect_error(EAFNOSUPPORT, "socket", [] { nk::tcp_listen(0, "::1"); });
    expect(bad_day.family == AF_INET6, "for the address ::1, socket() must be called with AF_INET6, the family of that address");
  }
  const std::size_t before = open_descriptors();
  const Today today({.reuse_errno = ENOBUFS});
  expect_error(ENOBUFS, "SO_REUSEADDR", [] { nk::tcp_listen(0); });
  expect(open_descriptors() == before, "setsockopt() failed, and the socket is still open");
}

TEST_CASE("TODO 2: listen() gets the backlog, and its failure is reported") {
  const Today today({.listen_errno = EADDRINUSE});
  expect_error(EADDRINUSE, "listen", [] { nk::tcp_listen(0, "127.0.0.1", 7); });
  expect(bad_day.backlog == 7, "the caller asked for a backlog of 7, but listen() got " + std::to_string(bad_day.backlog));
}

TEST_CASE("TODO 2: a port that somebody listens on is refused: \"bind ADDRESS:PORT: …\"") {
  const nk::UniqueFd first = nk::tcp_listen(0);
  const nk::SocketAddress taken = kernel_says(first.get());
  expect_error(EADDRINUSE, "bind " + taken.to_string(), [&] { nk::tcp_listen(taken.port()); });
  expect_error(EADDRNOTAVAIL, "bind 192.0.2.1:0", [] { nk::tcp_listen(0, "192.0.2.1"); });   // not ours
}

TEST_CASE("TODO 2: the reason survives, even if making the text changes errno") {
  const nk::UniqueFd first = nk::tcp_listen(0);
  const nk::SocketAddress taken = kernel_says(first.get());
  const std::string what = "bind " + taken.to_string();
  const Today today({.names_change_errno = true});
  expect_error(EADDRINUSE, what, [&] { nk::tcp_listen(taken.port()); });
}

TEST_CASE("TODO 1-2: a tcp_listen that fails leaves no descriptor open") {
  const nk::UniqueFd first = nk::tcp_listen(0);
  const std::uint16_t taken = kernel_says(first.get()).port();
  const std::size_t before = open_descriptors();
  for (int i = 0; i < 20; ++i) CHECK_THROWS(nk::tcp_listen(taken), std::system_error);
  const std::size_t more = open_descriptors() - before;
  expect(more == 0, "after 20 failed calls, " + std::to_string(more) + " more descriptors are open than before");
}

TEST_CASE("TODO 1: a server can restart at once on the same port") {
  nk::UniqueFd listener = nk::tcp_listen(0);
  const std::uint16_t port = kernel_says(listener.get()).port();
  nk::UniqueFd client = visit(listener);
  nk::UniqueFd conversation(::accept4(listener.get(), nullptr, nullptr, SOCK_CLOEXEC));
  conversation.reset();   // the server hangs up first, so TIME_WAIT is on its side
  client.reset();
  listener.reset();
  try {
    CHECK(static_cast<bool>(nk::tcp_listen(port)));
  } catch (const std::system_error& e) {
    throw nktest::Failure{"restarting failed (" + std::string(e.what()) + "):\n        set SO_REUSEADDR before bind()"};
  }
}

// ---- local_port ------------------------------------------------------------------------------

TEST_CASE("TODO 4: local_port tells the port on our side, for a listener and for a caller") {
  const nk::UniqueFd listener = nk::tcp_listen(0);
  const nk::UniqueFd client = visit(listener);
  for (const int fd : {listener.get(), client.get()}) {
    const std::uint16_t real = kernel_says(fd).port();
    const std::uint16_t got = nk::local_port(fd);
    expect(got == real, "local_port returned " + std::to_string(got) + ", but the port is " + std::to_string(real) +
                            (got == 0 ? ": did you set the length before getsockname()?"
                             : got == static_cast<std::uint16_t>(real >> 8 | real << 8) ? ": think of the byte order" : ""));
  }
}

TEST_CASE("TODO 4: local_port reports a failure") {
  expect_error(EBADF, "getsockname", [] { nk::local_port(-1); });
}

// ---- tcp_accept ------------------------------------------------------------------------------

TEST_CASE("TODO 3: tcp_accept returns the conversation, and says who has called") {
  const Watchdog watchdog("Does tcp_accept return as soon as accept4() has a client?");
  const nk::UniqueFd listener = nk::tcp_listen(0);
  const nk::UniqueFd client = visit(listener);
  const nk::Accepted accepted = nk::tcp_accept(listener.get());
  expect(accepted.fd.get() != listener.get(), "the conversation needs its own descriptor");
  CHECK_EQ(accepted.peer.to_string(), kernel_says(client.get()).to_string());

  nk::send_all(client.get(), nk::as_bytes("x"));
  nk::set_io_timeout(accepted.fd.get(), std::chrono::seconds(5));
  std::uint8_t byte = 0;
  CHECK_EQ(nk::recv_some(accepted.fd.get(), std::span(&byte, 1)), std::size_t{1});
  CHECK_EQ(static_cast<char>(byte), 'x');
}

TEST_CASE("TODO 1, 3: both sockets are close-on-exec") {
  const Watchdog watchdog("tcp_accept hangs.");
  const nk::UniqueFd listener = nk::tcp_listen(0);
  expect(::fcntl(listener.get(), F_GETFD) & FD_CLOEXEC, "tcp_listen: socket() needs SOCK_CLOEXEC");
  const nk::UniqueFd client = visit(listener);
  const nk::Accepted accepted = nk::tcp_accept(listener.get());
  expect(::fcntl(accepted.fd.get(), F_GETFD) & FD_CLOEXEC,
         "tcp_accept: the conversation does not inherit the flag. Use accept4() with SOCK_CLOEXEC");
}

TEST_CASE("TODO 3: a visitor who gave up in the queue and a signal: try again") {
  const Watchdog watchdog("tcp_accept hangs after EINTR or ECONNABORTED.");
  const nk::UniqueFd listener = nk::tcp_listen(0);
  const nk::UniqueFd client = visit(listener);
  const Today today({.accept_errnos = {ECONNABORTED, EINTR, ECONNABORTED}});
  std::string peer;
  try {
    peer = nk::tcp_accept(listener.get()).peer.to_string();
  } catch (const std::system_error& e) {
    throw nktest::Failure{"tcp_accept threw \"" + std::string(e.what()) + "\", but this was not the server's problem"};
  }
  expect(peer == kernel_says(client.get()).to_string(),
         "after a failed attempt the client's address was " + peer + ".\n        Set the length before EVERY accept4()");
}

TEST_CASE("TODO 3: any other error is thrown at once") {
  const Watchdog watchdog("Does tcp_accept try again after every error? Only EINTR and ECONNABORTED deserve that.");
  expect_error(EBADF, "accept", [] { nk::tcp_accept(-1); });
  const nk::UniqueFd listener = nk::tcp_listen(0);
  const nk::UniqueFd client = visit(listener);
  const Today today({.accept_errnos = {EMFILE}});
  expect_error(EMFILE, "accept", [&] { nk::tcp_accept(listener.get()); });
}

extern "C" void ignore_signal(int) {}

TEST_CASE("TODO 3: a real signal does not make tcp_accept fail") {
  const Watchdog watchdog("tcp_accept never saw the client.");
  const nk::UniqueFd listener = nk::tcp_listen(0);
  const std::uint16_t port = kernel_says(listener.get()).port();
  struct sigaction action{};
  action.sa_handler = ignore_signal;   // no SA_RESTART: accept4() will return EINTR
  ::sigaction(SIGUSR1, &action, nullptr);

  const pid_t parent = ::getpid();
  const pid_t child = ::fork();
  if (child < 0) nk::throw_errno("test: fork");   // with -1 we would wait below for a visitor who never comes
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
  expect(problem.empty(), "tcp_accept threw \"" + problem + "\": on EINTR, try again");
}

TEST_MAIN()
