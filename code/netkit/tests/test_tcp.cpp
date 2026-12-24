#include "nk/tcp.hpp"

#include <fcntl.h>
#include <pthread.h>
#include <signal.h>

#include <array>
#include <atomic>
#include <chrono>
#include <thread>

#include "nk/tcp_server.hpp"
#include "nktest.hpp"

using namespace std::chrono_literals;

struct Pair {
  nk::UniqueFd client, server;
};
static Pair connected_pair() {
  const nk::UniqueFd listener = nk::tcp_listen(0);
  nk::UniqueFd client = nk::tcp_connect("127.0.0.1", nk::local_port(listener.get()));
  nk::Accepted accepted = nk::tcp_accept(listener.get());
  return {std::move(client), std::move(accepted.fd)};
}

static int error_code(const std::function<void()>& action) {
  try {
    action();
  } catch (const std::system_error& e) {
    return e.code().value();
  }
  return 0;
}

TEST_CASE("bytes arrive, then end of stream") {
  Pair pair = connected_pair();
  CHECK(::fcntl(pair.client.get(), F_GETFD) & FD_CLOEXEC);
  nk::send_all(pair.client.get(), nk::as_bytes("hello"));
  pair.client.reset();
  std::array<std::uint8_t, 64> buffer;
  CHECK_EQ(nk::recv_some(pair.server.get(), buffer), 5u);
  CHECK_EQ(nk::to_text(std::span(buffer).first(5)), "hello");
  CHECK_EQ(nk::recv_some(pair.server.get(), buffer), 0u);
}

TEST_CASE("send_all gets a large message through a slow reader") {
  Pair pair = connected_pair();
  nk::Bytes big(8 * 1024 * 1024);
  for (std::size_t i = 0; i < big.size(); ++i) big[i] = static_cast<std::uint8_t>(i * 31 >> 8);
  std::thread sender([&] {
    nk::send_all(pair.client.get(), big);
    pair.client.reset();
  });
  nk::Bytes got, buffer(100'000);
  while (const std::size_t n = nk::recv_some(pair.server.get(), buffer)) {
    got.insert(got.end(), buffer.begin(), buffer.begin() + static_cast<std::ptrdiff_t>(n));
  }
  sender.join();
  CHECK(got == big);
}

TEST_CASE("writing to a closed peer is an exception, not a SIGPIPE") {
  Pair pair = connected_pair();
  pair.server.reset();
  const int code = error_code([&] {
    for (int i = 0; i < 100; ++i) {
      nk::send_all(pair.client.get(), nk::as_bytes("x"));
      std::this_thread::sleep_for(1ms);
    }
  });
  CHECK(code == EPIPE || code == ECONNRESET);
}

TEST_CASE("timeouts in both directions give EAGAIN") {
  Pair pair = connected_pair();
  nk::set_io_timeout(pair.client.get(), 50ms);
  std::array<std::uint8_t, 8> buffer;
  const auto start = std::chrono::steady_clock::now();
  CHECK_EQ(error_code([&] { nk::recv_some(pair.client.get(), buffer); }), EAGAIN);
  CHECK(std::chrono::steady_clock::now() - start >= 40ms);
  CHECK_EQ(error_code([&] { nk::send_all(pair.client.get(), nk::Bytes(32 * 1024 * 1024)); }), EAGAIN);
}

TEST_CASE("nobody listening is ECONNREFUSED") {
  std::uint16_t port = 0;
  { port = nk::local_port(nk::tcp_listen(0).get()); }
  CHECK_EQ(error_code([&] { nk::tcp_connect("127.0.0.1", port); }), ECONNREFUSED);
}

TEST_CASE("an empty buffer is refused") {
  Pair pair = connected_pair();
  CHECK_THROWS(nk::recv_some(pair.client.get(), {}), std::invalid_argument);
}

TEST_CASE("signals do not disturb a waiting recv or accept") {
  struct sigaction action{};
  action.sa_handler = [](int) {};   // no SA_RESTART: system calls return EINTR
  ::sigaction(SIGUSR1, &action, nullptr);

  Pair pair = connected_pair();
  const nk::UniqueFd listener = nk::tcp_listen(0);
  std::size_t received = 0;
  bool accepted = false;
  std::atomic<bool> done{false};
  std::thread waiter([&] {
    try {
      std::array<std::uint8_t, 8> buffer;
      received = nk::recv_some(pair.server.get(), buffer);
      accepted = static_cast<bool>(nk::tcp_accept(listener.get()).fd);
    } catch (const std::exception&) {
    }
    done = true;
  });
  const auto disturb = [&] {
    for (int i = 0; i < 20; ++i) {
      ::pthread_kill(waiter.native_handle(), SIGUSR1);
      std::this_thread::sleep_for(1ms);
    }
  };
  disturb();
  nk::send_all(pair.client.get(), nk::as_bytes("abc"));
  disturb();
  nk::UniqueFd visitor;
  if (!done) visitor = nk::tcp_connect("127.0.0.1", nk::local_port(listener.get()));
  waiter.join();
  CHECK_EQ(received, 3u);
  CHECK(accepted);
}

TEST_MAIN()
