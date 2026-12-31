// Tests for lab/…/include/nk/tcp.hpp (TODO 5 to 8). Everything stays inside this machine.
#include "nk/tcp.hpp"

#include <fcntl.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <exception>
#include <thread>

#include "bad_day.hpp"
#include "peer.hpp"

using namespace std::chrono_literals;
using testpeer::expect;
using testpeer::expect_error;
using testpeer::Listener;
using testpeer::Pair;
using testpeer::Watchdog;

// ---- helpers ---------------------------------------------------------------------------------

static nk::Bytes pattern(std::size_t size) {
  nk::Bytes data(size);
  for (std::size_t i = 0; i < size; ++i) data[i] = static_cast<std::uint8_t>(i * 31 >> 8 ^ i);
  return data;
}

// The peer's side: read until the end of the stream. Uses read(), so it has no bad days.
static nk::Bytes read_everything(int fd) {
  nk::Bytes all, buffer(100'000);
  ssize_t count = 0;
  while ((count = ::read(fd, buffer.data(), buffer.size())) > 0) {
    all.insert(all.end(), buffer.begin(), buffer.begin() + count);
  }
  return all;
}

static void peer_says(int fd, std::string_view text) {
  if (::write(fd, text.data(), text.size()) != static_cast<ssize_t>(text.size())) {
    nk::throw_errno("test peer: write");
  }
}

static void expect_same(const nk::Bytes& got, const nk::Bytes& sent) {
  if (got == sent) return;
  if (got.size() != sent.size()) {
    throw nktest::Failure{"the peer got " + std::to_string(got.size()) + " bytes, but you sent " +
                          std::to_string(sent.size())};
  }
  const auto at = std::mismatch(got.begin(), got.end(), sent.begin()).first - got.begin();
  throw nktest::Failure{"the peer got the right number of bytes, but they differ from byte " +
                        std::to_string(at) + " on. Does each send() start where the last stopped?"};
}

// ---- tcp_connect -----------------------------------------------------------------------------

TEST_CASE("TODO 5: tcp_connect reaches a listening peer") {
  const Watchdog watchdog("Does tcp_connect return after the first success?");
  const Listener listener;
  const nk::UniqueFd fd = nk::tcp_connect("127.0.0.1", listener.port());
  CHECK(static_cast<bool>(fd));
  const nk::UniqueFd visitor = listener.accept();
  peer_says(visitor.get(), "x");
  char letter = 0;
  CHECK_EQ(::read(fd.get(), &letter, 1), 1);
  CHECK_EQ(letter, 'x');
}

TEST_CASE("TODO 5: the socket is created with SOCK_CLOEXEC") {
  const Watchdog watchdog("tcp_connect hangs.");
  const Listener listener;
  const nk::UniqueFd fd = nk::tcp_connect("127.0.0.1", listener.port());
  CHECK(::fcntl(fd.get(), F_GETFD) & FD_CLOEXEC);
}

TEST_CASE("TODO 5: nobody listening: system_error ECONNREFUSED, \"connect to HOST:PORT: …\"") {
  const Watchdog watchdog("tcp_connect hangs.");
  std::uint16_t port = 0;
  { port = Listener().port(); }   // closed again, so nobody is there
  expect_error(ECONNREFUSED, "connect to 127.0.0.1:" + std::to_string(port), [&] { nk::tcp_connect("127.0.0.1", port); });
}

TEST_CASE("TODO 5: when the first address refuses, the next one is tried") {
  const Watchdog watchdog("tcp_connect hangs.");
  const Listener listener;   // only on 127.0.0.1, which is the second address of "two-doors"
  const auto problem = testpeer::problem_of([&] { nk::tcp_connect("two-doors", listener.port()); });
  expect(problem.message.empty(), "the name has two addresses. The first refuses, and somebody listens at the second,\n"
                                  "        but tcp_connect gave up: \"" + problem.message + "\"");
}

TEST_CASE("TODO 5: each socket gets the family of its address") {
  const Watchdog watchdog("tcp_connect hangs.");
  const Today today({.bad_sockets = 1});   // so that nobody is really called
  testpeer::problem_of([] { nk::tcp_connect("::1", 9000); });
  expect(bad_day.family == AF_INET6, "for the address ::1, socket() must be called with AF_INET6, the family of that address");
}

TEST_CASE("TODO 5: a socket() that fails is a failed attempt too: the next address is tried") {
  const Watchdog watchdog("tcp_connect hangs.");
  const Listener listener;
  const Today today({.bad_sockets = 1});
  const auto problem = testpeer::problem_of([&] { nk::tcp_connect("two-doors", listener.port()); });
  expect(problem.message.empty(), "socket() failed for the first address, and somebody listens at the second,\n"
                                  "        but tcp_connect gave up: \"" + problem.message + "\"");
}

TEST_CASE("TODO 5: when all fail, the error is that of the LAST attempt") {
  const Watchdog watchdog("tcp_connect hangs.");
  std::uint16_t port = 0;
  { port = Listener().port(); }
  const std::string what = "connect to two-doors:" + std::to_string(port);
  const auto attempt = [&](int bad_sockets) {
    const Today today({.bad_sockets = bad_sockets});
    return testpeer::problem_of([&] { nk::tcp_connect("two-doors", port); });
  };
  const auto refused = attempt(1);   // first address: no socket; second address: refused
  expect(refused.code == ECONNREFUSED, "no socket for the first address, the second refuses: expected\n        \"" + what +
                                           ": Connection refused\", but got\n        \"" + refused.message + "\"");
  const auto no_socket = attempt(2);   // no socket for either
  expect(no_socket.code == EAFNOSUPPORT, "socket() fails for both addresses: expected\n        \"" + what +
                                             ": Address family not supported by protocol\", but got\n        \"" +
                                             no_socket.message + "\"");
}

TEST_CASE("TODO 5: the errno of the failed connect survives the clean-up") {
  const Watchdog watchdog("tcp_connect hangs.");
  std::uint16_t port = 0;
  { port = Listener().port(); }
  const Today today({.close_changes_errno = true});
  const auto problem = testpeer::problem_of([&] { nk::tcp_connect("two-doors", port); });
  expect(problem.code == ECONNREFUSED, "expected \"Connection refused\", but got \"" + problem.message +
                                           "\".\n        close() has changed errno in between, and it may do that");
}

TEST_CASE("TODO 5: failed attempts do not leave descriptors open") {
  const Watchdog watchdog("tcp_connect hangs.");
  std::uint16_t port = 0;
  { port = Listener().port(); }
  const std::size_t before = testpeer::open_descriptors();
  for (int i = 0; i < 20; ++i) {
    CHECK_EQ(testpeer::problem_of([&] { nk::tcp_connect("127.0.0.1", port); }).code, ECONNREFUSED);
  }
  const std::size_t after = testpeer::open_descriptors();
  expect(after == before, "after 20 failed calls, " + std::to_string(after - before) + " more descriptors are open than before");
}

// ---- set_io_timeout --------------------------------------------------------------------------

static long microseconds_set(int fd, int option) {
  timeval tv{};
  socklen_t length = sizeof tv;
  if (::getsockopt(fd, SOL_SOCKET, option, &tv, &length) != 0) nk::throw_errno("getsockopt");
  return static_cast<long>(tv.tv_sec * 1'000'000 + tv.tv_usec);
}

TEST_CASE("TODO 6: 1500 ms is 1 second and 500000 microseconds, in both directions") {
  const Pair pair;
  nk::set_io_timeout(pair.mine.get(), 1500ms);
  // The kernel counts in ticks of up to 10 ms and rounds up.
  const long receive = microseconds_set(pair.mine.get(), SO_RCVTIMEO);
  const long send = microseconds_set(pair.mine.get(), SO_SNDTIMEO);
  if (receive < 1'500'000 || receive > 1'520'000) {
    throw nktest::Failure{"SO_RCVTIMEO is " + std::to_string(receive) + " microseconds, expected 1500000"};
  }
  if (send < 1'500'000 || send > 1'520'000) {
    throw nktest::Failure{"SO_SNDTIMEO is " + std::to_string(send) + " microseconds, expected 1500000"};
  }
}

TEST_CASE("TODO 6: zero switches the timeout off again") {
  const Pair pair;
  nk::set_io_timeout(pair.mine.get(), 200ms);
  nk::set_io_timeout(pair.mine.get(), 0ms);
  CHECK_EQ(microseconds_set(pair.mine.get(), SO_RCVTIMEO), 0);
  CHECK_EQ(microseconds_set(pair.mine.get(), SO_SNDTIMEO), 0);
}

TEST_CASE("TODO 6: a failing setsockopt is reported") {
  CHECK_THROWS((nk::set_io_timeout(-1, 200ms), 0), std::system_error);
}

// ---- send_all --------------------------------------------------------------------------------

TEST_CASE("TODO 7: send_all delivers a short message") {
  const Watchdog watchdog("Does the loop in send_all end when nothing is left?");
  Pair pair;
  nk::send_all(pair.mine.get(), nk::as_bytes("temp=21.4\n"));
  pair.mine.reset();
  CHECK_EQ(nk::to_text(read_everything(pair.theirs.get())), "temp=21.4\n");
}

TEST_CASE("TODO 7: nothing to send means no send() at all") {
  const Watchdog watchdog("Does send_all loop for ever on empty data?");
  const Pair pair;
  const Today today({});
  nk::send_all(pair.mine.get(), {});
  CHECK_EQ(bad_day.sends, 0);
}

TEST_CASE("TODO 7: the kernel accepts only 1000 bytes per send: everything still arrives") {
  const Watchdog watchdog("Does send_all step over the bytes that were accepted?");
  Pair pair;
  const nk::Bytes data = pattern(20'500);
  {
    const Today today({.max_send = 1000});
    nk::send_all(pair.mine.get(), data);
  }
  pair.mine.reset();
  expect_same(read_everything(pair.theirs.get()), data);
}

TEST_CASE("TODO 7: 8 MiB arrive complete and in order at a peer that reads late") {
  const Watchdog watchdog("send_all and the peer wait for each other.");
  Pair pair;
  const nk::Bytes data = pattern(8 * 1024 * 1024);
  nk::Bytes got;
  std::thread reader([&] {
    std::this_thread::sleep_for(50ms);
    got = read_everything(pair.theirs.get());
  });
  std::exception_ptr problem;
  try {
    nk::send_all(pair.mine.get(), data);
  } catch (...) {
    problem = std::current_exception();   // first let the reader finish, then report
  }
  pair.mine.reset();
  reader.join();
  if (problem) std::rethrow_exception(problem);
  expect_same(got, data);
}

TEST_CASE("TODO 7: an interrupted send (EINTR) is repeated") {
  const Watchdog watchdog("send_all hangs after EINTR.");
  Pair pair;
  const Today today({.interruptions = 3});
  const auto problem = testpeer::problem_of([&] { nk::send_all(pair.mine.get(), nk::as_bytes("abc")); });
  expect(problem.message.empty(), "a signal came in between, and send_all threw \"" + problem.message + "\" instead of calling send() again");
  pair.mine.reset();
  CHECK_EQ(nk::to_text(read_everything(pair.theirs.get())), "abc");
}

static volatile std::sig_atomic_t sigpipe_arrived = 0;

TEST_CASE("TODO 7: the peer has read everything and closed: system_error EPIPE, and no SIGPIPE") {
  const Watchdog watchdog("send_all hangs although the peer has gone.");
  std::signal(SIGPIPE, [](int) { sigpipe_arrived = 1; });   // note it instead of dying
  sigpipe_arrived = 0;
  Pair pair;
  pair.theirs.reset();
  // Nothing was left unread, so our kernel has a goodbye and no reset. The first send still succeeds.
  // Its answer tells our kernel that nobody is there any more, and from then on it is EPIPE.
  const auto problem = testpeer::problem_of([&] {
    for (int i = 0; i < 100; ++i) {
      nk::send_all(pair.mine.get(), nk::as_bytes("x"));
      std::this_thread::sleep_for(5ms);
    }
  });
  if (sigpipe_arrived) {
    throw nktest::Failure{"send() raised SIGPIPE, which normally kills the program. Which flag prevents that?"};
  }
  expect(problem.message == "send: Broken pipe", "expected \"send: Broken pipe\", but got \"" + problem.message + "\"");
}

TEST_CASE("TODO 7: a peer that never reads: EAGAIN when the timeout is over") {
  const Watchdog watchdog("Does send_all repeat the call after EAGAIN? Only EINTR deserves that.");
  const Pair pair;
  const timeval limit{0, 100'000};
  ::setsockopt(pair.mine.get(), SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof limit);
  const nk::Bytes data(64 * 1024 * 1024);   // far more than the kernel will keep for us
  expect_error(EAGAIN, "send", [&] { nk::send_all(pair.mine.get(), data); });
}

// ---- recv_some -------------------------------------------------------------------------------

TEST_CASE("TODO 8: recv_some returns what is there, without waiting for a full buffer") {
  const Watchdog watchdog("Does recv_some wait until the buffer is full? One recv() is enough.");
  const Pair pair;
  peer_says(pair.theirs.get(), "led=on\n");
  std::array<std::uint8_t, 64> buffer{};
  CHECK_EQ(nk::recv_some(pair.mine.get(), buffer), 7u);
  CHECK_EQ(nk::to_text(nk::ByteView(buffer).first(7)), "led=on\n");
}

TEST_CASE("TODO 8: a stream has no messages: two sends, read 5 bytes at a time") {
  const Watchdog watchdog("recv_some hangs.");
  Pair pair;
  peer_says(pair.theirs.get(), "led=on\n");
  peer_says(pair.theirs.get(), "led=off\n");
  pair.theirs.reset();
  std::string all;
  std::array<std::uint8_t, 5> buffer{};
  while (const std::size_t count = nk::recv_some(pair.mine.get(), buffer)) {
    CHECK(count <= buffer.size());
    all += nk::to_text(nk::ByteView(buffer).first(count));
  }
  CHECK_EQ(all, "led=on\nled=off\n");
}

TEST_CASE("TODO 8: 0 means that the peer has closed") {
  const Watchdog watchdog("recv_some does not return at the end of the stream.");
  Pair pair;
  pair.theirs.reset();
  std::array<std::uint8_t, 8> buffer{};
  CHECK_EQ(nk::recv_some(pair.mine.get(), buffer), 0u);
}

TEST_CASE("TODO 8: an interrupted recv (EINTR) is repeated") {
  const Watchdog watchdog("recv_some hangs after EINTR.");
  const Pair pair;
  peer_says(pair.theirs.get(), "abc");
  std::array<std::uint8_t, 8> buffer{};
  const Today today({.interruptions = 3});
  std::size_t count = 0;
  const auto problem = testpeer::problem_of([&] { count = nk::recv_some(pair.mine.get(), buffer); });
  expect(problem.message.empty(), "a signal came in between, and recv_some threw \"" + problem.message + "\" instead of calling recv() again");
  CHECK_EQ(count, 3u);
}

TEST_CASE("TODO 8: a silent peer: EAGAIN when the timeout is over") {
  const Watchdog watchdog("Does recv_some repeat the call after EAGAIN? Only EINTR deserves that.");
  const Pair pair;
  const timeval limit{0, 100'000};
  ::setsockopt(pair.mine.get(), SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
  std::array<std::uint8_t, 8> buffer{};
  const auto start = std::chrono::steady_clock::now();
  expect_error(EAGAIN, "recv", [&] { nk::recv_some(pair.mine.get(), buffer); });
  CHECK(std::chrono::steady_clock::now() - start >= 90ms);
}

TEST_CASE("given: recv_some refuses an empty buffer") {
  const Pair pair;
  CHECK_THROWS(nk::recv_some(pair.mine.get(), {}), std::invalid_argument);
}

TEST_MAIN()
