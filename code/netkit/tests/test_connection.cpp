#include "nk/connection.hpp"

#include <map>
#include <string>

#include "nk/tcp.hpp"
#include "nk/tcp_server.hpp"
#include "nktest.hpp"
using namespace std::chrono_literals;
using nk::Connection;

namespace {
struct Pair {   // server side non-blocking in the Connection, client side a plain socket
  nk::UniqueFd server, client;
  Pair() {
    const auto listener = nk::tcp_listen(0);
    client = nk::tcp_connect("127.0.0.1", nk::local_port(listener.get()));
    server = nk::tcp_accept(listener.get()).fd;
    nk::set_io_timeout(client.get(), 2s);
  }
};
void run(nk::EventLoop& loop) { while (loop.run_once(20ms)) {} }
std::string receive(int fd) {
  std::uint8_t buffer[65536];
  return nk::to_text(nk::ByteView(buffer, nk::recv_some(fd, buffer)));
}
const Connection::DataHandler echo = [](Connection& c, nk::ByteView data) { c.send(data); };
}  // namespace

TEST_CASE("the loop keeps the connection alive until it is closed") {
  nk::EventLoop loop;
  Pair pair;
  int closed = 0;
  std::weak_ptr<Connection> watch =
      Connection::create(loop, std::move(pair.server), echo, [&](Connection& c) {
        CHECK(c.fd() >= 0);
        CHECK(!c.open());
        ++closed;
      });
  CHECK(!watch.expired());
  nk::send_all(pair.client.get(), nk::as_bytes("hi"));
  run(loop);
  CHECK_EQ(receive(pair.client.get()), "hi");
  pair.client.reset();
  run(loop);
  CHECK_EQ(closed, 1);
  CHECK(watch.expired());
}

TEST_CASE("a large answer is buffered and arrives complete") {
  nk::EventLoop loop;
  Pair pair;
  std::string text(8'000'000, ' ');
  for (std::size_t i = 0; i < text.size(); ++i) text[i] = static_cast<char>('a' + i % 26);
  auto c = Connection::create(loop, std::move(pair.server), nullptr, nullptr, 10'000'000);
  c->send(nk::as_bytes(text));
  CHECK(c->buffered() > 0);
  c->close_after_flush();
  CHECK(!c->open());
  c->send(nk::as_bytes("ignored"));
  std::string got;
  while (true) {
    loop.run_once(0ms);
    const std::string part = receive(pair.client.get());
    if (part.empty()) break;
    got += part;
  }
  CHECK_EQ(got.size(), text.size());
  CHECK(got == text);
  CHECK_EQ(c->buffered(), 0u);
}

TEST_CASE("an idle connection does not make the loop spin") {
  nk::EventLoop loop;
  Pair pair;
  auto c = Connection::create(loop, std::move(pair.server), nullptr, nullptr);
  c->send(nk::as_bytes("x"));
  CHECK(!loop.run_once(20ms));   // not EPOLLOUT again and again
}

TEST_CASE("too much unsent data closes the connection, but not inside send") {
  nk::EventLoop loop;
  std::map<int, std::shared_ptr<Connection>> clients;
  std::vector<Pair> pairs(3);
  for (auto& pair : pairs) {
    auto c = Connection::create(loop, std::move(pair.server), nullptr,
                                [&](Connection& gone) { clients.erase(gone.fd()); }, 100'000);
    clients[c->fd()] = c;
  }
  const nk::Bytes chunk(1'000'000);
  // The natural way to write a broadcast. It must survive clients that fail in the middle.
  for (int round = 0; round < 20; ++round) {
    for (auto& [fd, client] : clients) client->send(chunk);
  }
  CHECK_EQ(clients.size(), 3u);
  for (auto& [fd, client] : clients) CHECK(!client->open());
  run(loop);
  CHECK_EQ(clients.size(), 0u);
}

TEST_CASE("exactly max_buffered bytes are allowed") {
  nk::EventLoop loop;
  Pair pair;
  auto c = Connection::create(loop, std::move(pair.server), nullptr, nullptr, 10);
  const nk::Bytes big(1'000'000);   // fill the kernel's buffers first
  while (nk::write_nonblocking(c->fd(), big).status == nk::IoStatus::Ok) {}
  while (c->buffered() == 0) c->send(nk::as_bytes("x"));
  CHECK_EQ(c->buffered(), 1u);
  c->send(nk::Bytes(9));
  CHECK(c->open());
  CHECK_EQ(c->buffered(), 10u);
  c->send(nk::Bytes(1));
  CHECK(!c->open());
}

TEST_CASE("a handler may close its own connection, twice, and from on_close") {
  nk::EventLoop loop;
  Pair pair;
  int closed = 0;
  std::weak_ptr<Connection> watch = Connection::create(
      loop, std::move(pair.server),
      [text = std::string(100, 'x')](Connection& c, nk::ByteView) {
        c.close();
        c.close();
        CHECK_EQ(text.size(), 100u);   // our captures are still alive
      },
      [&](Connection& c) {
        ++closed;
        c.close();
        c.send(nk::as_bytes("too late"));
      });
  nk::send_all(pair.client.get(), nk::as_bytes("x"));
  run(loop);
  CHECK_EQ(closed, 1);
  CHECK(watch.expired());
  CHECK_EQ(receive(pair.client.get()), "");
}

TEST_CASE("closing through a plain reference from outside the loop is safe") {
  nk::EventLoop loop;
  Pair pair;
  int closed = 0;
  Connection& c = *Connection::create(loop, std::move(pair.server), echo, [&](Connection&) { ++closed; });
  c.close();   // the loop held the last shared_ptr
  CHECK_EQ(closed, 1);
}

TEST_CASE("one handler may close another connection that is ready in the same turn") {
  nk::EventLoop loop;
  Pair one, two;
  std::vector<std::shared_ptr<Connection>> all;
  int handled = 0;
  const auto close_all = [&](Connection&, nk::ByteView) {
    ++handled;
    for (auto& c : all) c->close();
  };
  nk::send_all(one.client.get(), nk::as_bytes("x"));
  nk::send_all(two.client.get(), nk::as_bytes("x"));
  all.push_back(Connection::create(loop, std::move(one.server), close_all, nullptr));
  all.push_back(Connection::create(loop, std::move(two.server), close_all, nullptr));
  run(loop);
  CHECK_EQ(handled, 1);
}

TEST_CASE("a client that stops sending still gets its answer") {
  nk::EventLoop loop;
  Pair pair;
  const std::string text(5'000'000, 'z');
  int closed = 0;
  Connection::create(loop, std::move(pair.server),
                     [&](Connection& c, nk::ByteView) { c.send(nk::as_bytes(text)); },
                     [&](Connection&) { ++closed; }, 10'000'000);
  nk::send_all(pair.client.get(), nk::as_bytes("give"));
  ::shutdown(pair.client.get(), SHUT_WR);
  std::size_t got = 0;
  while (true) {
    loop.run_once(0ms);
    loop.run_once(0ms);
    const std::size_t part = receive(pair.client.get()).size();
    if (part == 0) break;
    got += part;
  }
  CHECK_EQ(got, text.size());
  CHECK_EQ(closed, 1);
}

TEST_CASE("a client that vanishes while we flush ends the connection") {
  nk::EventLoop loop;
  Pair pair;
  int closed = 0;
  auto c = Connection::create(loop, std::move(pair.server), nullptr,
                              [&](Connection&) { ++closed; }, 30'000'000);
  c->send(nk::Bytes(20'000'000));
  c->close_after_flush();
  CHECK_EQ(closed, 0);
  pair.client.reset();
  run(loop);
  CHECK_EQ(closed, 1);
}

TEST_CASE("destroying the loop frees its connections") {
  Pair pair;
  std::weak_ptr<Connection> watch;
  {
    nk::EventLoop loop;
    watch = Connection::create(loop, std::move(pair.server), echo, nullptr);
  }
  CHECK(watch.expired());
}

TEST_MAIN()
