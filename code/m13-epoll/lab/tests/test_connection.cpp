#include <map>
#include <memory>
#include <string>
#include <vector>

#include "helpers.hpp"
#include "nk/connection.hpp"
using nk::Connection;

namespace {
const Connection::DataHandler echo = [](Connection& c, nk::ByteView data) { c.send(data); };

std::string pattern(std::size_t size) {
  std::string text(size, ' ');
  for (std::size_t i = 0; i < size; ++i) text[i] = static_cast<char>('a' + i % 26);
  return text;
}
}  // namespace

TEST_CASE("TODO 5: the loop alone keeps a connection alive") {
  nk::EventLoop loop;
  TcpPair tcp;
  std::string got;
  const std::weak_ptr<Connection> watcher = Connection::create(
      loop, std::move(tcp.server),
      [&](Connection&, nk::ByteView data) { got += nk::to_text(data); }, nullptr);
  require(!watcher.expired(), "nobody owns the connection: the handler in the loop must capture the shared_ptr");
  nk::send_all(tcp.client.get(), nk::as_bytes("hi"));
  settle(loop);
  CHECK_EQ(got, "hi");
}

TEST_CASE("TODO 6: when the client hangs up, on_close runs once and the object is freed") {
  nk::EventLoop loop;
  TcpPair tcp;
  int closed = 0;
  const std::weak_ptr<Connection> watcher =
      Connection::create(loop, std::move(tcp.server), nullptr, [&](Connection& c) {
        ++closed;
        require(c.fd() >= 0, "fd() must still be valid inside on_close");
        require(!c.open(), "open() must be false inside on_close");
      });
  tcp.client.reset();
  settle(loop);
  CHECK_EQ(closed, 1);
  require(watcher.expired(), "the connection was closed, but somebody still owns it: was it removed from the loop?");
}

TEST_CASE("TODO 6: a data handler may close its own connection, twice, and again in on_close") {
  nk::EventLoop loop;
  TcpPair tcp;
  int closed = 0;
  const std::weak_ptr<Connection> watcher = Connection::create(
      loop, std::move(tcp.server),
      [text = std::string(100, 'x')](Connection& c, nk::ByteView) {
        c.close();
        c.close();
        CHECK_EQ(text.size(), 100u);   // this handler lives inside the connection
      },
      [&](Connection& c) {
        ++closed;
        c.close();
      });
  nk::send_all(tcp.client.get(), nk::as_bytes("x"));
  settle(loop);
  CHECK_EQ(closed, 1);
  CHECK(watcher.expired());
  CHECK_EQ(receive(tcp.client.get()), "");   // the client sees the end
}

TEST_CASE("TODO 6: closing from outside the loop is safe, even if the loop held the last share") {
  nk::EventLoop loop;
  TcpPair tcp;
  int closed = 0;
  Connection& c = *Connection::create(loop, std::move(tcp.server), nullptr, [&](Connection&) { ++closed; });
  c.close();
  CHECK_EQ(closed, 1);
}

TEST_CASE("TODO 7: send delivers, and leaves the loop at rest") {
  nk::EventLoop loop;
  TcpPair tcp;
  const auto c = Connection::create(loop, std::move(tcp.server), echo, nullptr);
  nk::send_all(tcp.client.get(), nk::as_bytes("echo me"));
  settle(loop);
  CHECK_EQ(receive(tcp.client.get()), "echo me");
  CHECK_EQ(c->buffered(), 0u);
  require(!loop.run_once(20ms), "the connection is idle, but the loop wakes up: EPOLLOUT without need");
}

TEST_CASE("TODO 7: too much unsent data fails the connection, but not inside send") {
  nk::EventLoop loop;
  std::map<int, std::shared_ptr<Connection>> clients;
  std::vector<TcpPair> pairs(3);
  for (TcpPair& tcp : pairs) {
    const auto c = Connection::create(loop, std::move(tcp.server), nullptr,
                                      [&](Connection& gone) { clients.erase(gone.fd()); }, 100'000);
    clients[c->fd()] = c;
  }
  const nk::Bytes chunk(1'000'000);
  for (int round = 0; round < 20; ++round) {
    for (auto& [fd, client] : clients) client->send(chunk);   // nobody reads
  }
  require(clients.size() == 3, "send() called on_close itself: use fail() and let the loop close");
  for (auto& [fd, client] : clients) {
    require(!client->open(), "far more than max_buffered is waiting, and the connection is still open");
  }
  settle(loop);
  CHECK_EQ(clients.size(), 0u);
}

TEST_CASE("TODO 7: exactly max_buffered bytes are allowed") {
  nk::EventLoop loop;
  TcpPair tcp;
  const auto c = Connection::create(loop, std::move(tcp.server), nullptr, nullptr, 10);
  const nk::Bytes big(1'000'000);   // fill the kernel's buffers first
  while (nk::write_nonblocking(c->fd(), big).status == nk::IoStatus::Ok) {}
  for (int i = 0; i < 1'000'000 && c->buffered() == 0; ++i) c->send(nk::as_bytes("x"));
  CHECK_EQ(c->buffered(), 1u);
  c->send(nk::Bytes(9));
  require(c->open(), "10 bytes are waiting and max_buffered is 10: that is still allowed");
  CHECK_EQ(c->buffered(), 10u);
  c->send(nk::Bytes(1));
  require(!c->open(), "11 bytes would be waiting and max_buffered is 10: fail()");
}

TEST_CASE("TODO 8: a large answer arrives complete and in order, then the connection closes") {
  nk::EventLoop loop;
  TcpPair tcp;
  const std::string text = pattern(8'000'000);
  int closed = 0;
  const auto c = Connection::create(loop, std::move(tcp.server), nullptr,
                                    [&](Connection&) { ++closed; }, 10'000'000);
  const std::string_view all = text;
  c->send(nk::as_bytes(all.substr(0, 7'000'000)));
  require(c->buffered() > 0, "the kernel cannot take 7 MB at once: the rest belongs in output_");
  c->send(nk::as_bytes(all.substr(7'000'000)));   // must queue behind the first part
  c->close_after_flush();
  c->send(nk::as_bytes("ignored, because the connection is no longer open"));
  CHECK_EQ(closed, 0);
  std::string got;
  for (std::string part = "?"; !part.empty();) {
    loop.run_once(0ms);
    part = receive(tcp.client.get());
    got += part;
    require(got.size() <= text.size(), "the client got more than was sent: erase from output_ what was taken");
  }
  CHECK_EQ(got.size(), text.size());
  const auto wrong = std::mismatch(got.begin(), got.end(), text.begin()).first - got.begin();
  require(got == text, "the answer is wrong from byte " + std::to_string(wrong) +
                           " on: was something sent twice, or did a later send() overtake?");
  CHECK_EQ(closed, 1);
}

TEST_CASE("TODO 8: new data queues behind old data, and an empty queue leaves the loop at rest") {
  nk::EventLoop loop;
  TcpPair tcp;
  const std::string text = pattern(8'000'000);
  const std::string_view all = text;
  const auto c = Connection::create(loop, std::move(tcp.server), nullptr, nullptr, 10'000'000);
  c->send(nk::as_bytes(all.substr(0, 7'000'000)));
  const std::size_t queued = c->buffered();
  // The client reads all that the kernel holds. Now there is room, but the queue goes first.
  std::string got;
  while (got.size() < 7'000'000 - queued) got += receive(tcp.client.get());
  c->send(nk::as_bytes(all.substr(7'000'000)));
  for (int turn = 0; turn < 5000 && got.size() < text.size(); ++turn) {
    loop.run_once(100ms);
    got += receive(tcp.client.get());
  }
  require(got.size() <= text.size(), "the client got more than was sent: erase from output_ what was taken");
  CHECK_EQ(got.size(), text.size());
  require(got == text, "all bytes arrived, but in the wrong order: did send() overtake the queue?");
  settle(loop);
  CHECK_EQ(c->buffered(), 0u);
  CHECK(c->open());
}

TEST_CASE("TODO 8: a client that stops sending still gets its answer") {
  nk::EventLoop loop;
  TcpPair tcp;
  const std::string text = pattern(5'000'000);
  int closed = 0;
  Connection::create(loop, std::move(tcp.server),
                     [&](Connection& c, nk::ByteView) { c.send(nk::as_bytes(text)); },
                     [&](Connection&) { ++closed; }, 10'000'000);
  nk::send_all(tcp.client.get(), nk::as_bytes("give"));
  ::shutdown(tcp.client.get(), SHUT_WR);
  std::size_t got = 0;
  for (std::size_t part = 1; part > 0; got += part) {
    loop.run_once(0ms);
    loop.run_once(0ms);
    part = receive(tcp.client.get()).size();
    require(got <= text.size(), "the client got more than was sent: erase from output_ what was taken");
  }
  CHECK_EQ(got, text.size());
  CHECK_EQ(closed, 1);
}

TEST_CASE("TODO 8: a client that vanishes while we flush ends the connection") {
  nk::EventLoop loop;
  TcpPair tcp;
  int closed = 0;
  const auto c = Connection::create(loop, std::move(tcp.server), nullptr,
                                    [&](Connection&) { ++closed; }, 30'000'000);
  c->send(nk::Bytes(20'000'000));
  c->close_after_flush();
  CHECK_EQ(closed, 0);
  tcp.client.reset();
  settle(loop);
  CHECK_EQ(closed, 1);
}

TEST_MAIN()
