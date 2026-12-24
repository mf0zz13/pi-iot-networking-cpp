// The proxy on its own. Client, server and proxy live in this one thread: the tests turn the loop by
// hand, so nothing here depends on who is faster.
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <functional>
#include <string>
#include <system_error>

#include <nktest.hpp>

#include "chaos_proxy.hpp"
#include "nk/tcp.hpp"

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

namespace {

void require(bool condition, const std::string& otherwise) {
  if (!condition) throw nktest::Failure{otherwise};
}

void turn(nk::EventLoop& loop, std::chrono::milliseconds how_long) {
  for (const auto end = Clock::now() + how_long; Clock::now() < end;) loop.run_once(5ms);
}

// Turns the loop until something is true. Gives up after 10 seconds.
void until(nk::EventLoop& loop, const std::string& what, const std::function<bool()>& done) {
  const auto deadline = Clock::now() + 10s;
  while (!done()) {
    require(Clock::now() < deadline, "waited 10 seconds, but " + what + " did not happen");
    loop.run_once(5ms);
  }
}

// One end of a connection. hear() takes what is there and never waits.
struct End {
  nk::UniqueFd fd;
  std::string heard;
  bool ended = false;    // the other side has finished
  bool reset = false;    // ... and it was with a reset

  void say(const std::string& text) const { nk::send_all(fd.get(), nk::as_bytes(text)); }
  void hear() {
    char buffer[65536];
    while (!ended) {
      const ssize_t n = ::recv(fd.get(), buffer, sizeof buffer, MSG_DONTWAIT);
      if (n > 0) heard.append(buffer, static_cast<std::size_t>(n));
      else if (n < 0 && errno == EAGAIN) return;
      else {
        ended = true;
        reset = n < 0 && errno == ECONNRESET;
      }
    }
  }
};

struct Bench {
  nk::EventLoop loop;
  nk::UniqueFd listener = nk::tcp_listen(0);
  ChaosProxy proxy{loop, 0, "127.0.0.1", nk::local_port(listener.get())};
  End client, server;

  void order(const std::string& text) { proxy.set(changed(proxy.faults(), text)); }
  // A visitor comes in, and a second connection arrives at the server.
  void visit(End& client_end, End& server_end) {
    client_end = End{nk::tcp_connect("127.0.0.1", proxy.port()), "", false, false};
    until(loop, "a connection to the server", [&] {
      pollfd entry{listener.get(), POLLIN, 0};
      return ::poll(&entry, 1, 0) == 1;
    });
    server_end = End{nk::tcp_accept(listener.get()).fd, "", false, false};
  }
  void visit() { visit(client, server); }
  void hears(End& end, const std::string& text) {
    until(loop, "\"" + text.substr(0, 40) + "\" at the other end", [&] {
      end.hear();
      return end.heard.size() >= text.size() || end.ended;
    });
    require(end.heard == text, "expected \"" + text.substr(0, 60) + "\", got \"" + end.heard.substr(0, 60) + "\"");
  }
  void ends(End& end) {
    until(loop, "the end of the connection", [&] {
      end.hear();
      return end.ended;
    });
  }
};

std::string show(const std::vector<nk::Bytes>& pieces) {
  std::string text;
  for (const nk::Bytes& piece : pieces) text += "[" + nk::to_text(piece) + "]";
  return text;
}

}  // namespace

TEST_CASE("TODO 1: damage() hits bytes N, 2N, 3N, also across calls") {
  nk::Bytes first{'a', 'b', 'c', 'd'}, second{'e', 'f', 'g'};
  std::uint64_t seen = 0;
  damage(first, 3, seen);
  damage(second, 3, seen);
  CHECK_EQ(nk::to_text(first), "abbd");       // c = 0x63 becomes 0x62 = b
  CHECK_EQ(nk::to_text(second), "egg");       // byte 6: f = 0x66 becomes 0x67 = g
  CHECK_EQ(seen, std::uint64_t{7});
  damage(first, 0, seen);
  CHECK_EQ(nk::to_text(first), "abbd");       // 0 = off
  CHECK_EQ(seen, std::uint64_t{11});          // but it still counts
}

TEST_CASE("TODO 2: pieces_of() cuts, keeps the order, and loses nothing") {
  CHECK_EQ(show(pieces_of(nk::as_bytes("abcdefgh"), 3)), "[abc][def][gh]");
  CHECK_EQ(show(pieces_of(nk::as_bytes("abcdef"), 3)), "[abc][def]");
  CHECK_EQ(show(pieces_of(nk::as_bytes("ab"), 3)), "[ab]");
  CHECK_EQ(show(pieces_of(nk::as_bytes("abcdef"), 0)), "[abcdef]");
  CHECK_EQ(show(pieces_of({}, 3)), "");
  CHECK_EQ(show(pieces_of({}, 0)), "");
}

TEST_CASE("without faults: bytes pass in both directions, for two visitors at once") {
  Bench b;
  End other_client, other_server;
  b.visit();
  b.visit(other_client, other_server);
  b.client.say("hello");
  other_client.say("other");
  b.hears(b.server, "hello");
  b.hears(other_server, "other");
  b.server.say("welcome");
  b.hears(b.client, "welcome");
  CHECK_EQ(b.proxy.visitors(), std::size_t{2});
}

TEST_CASE("a polite end is passed on, after everything that was said before") {
  Bench b;
  b.visit();
  b.order("delay 200");
  b.client.say("last words");
  b.client.fd.reset();
  b.hears(b.server, "last words");
  b.ends(b.server);
  require(!b.server.reset, "the client ended politely, but the server got a reset");
  until(b.loop, "forgetting the visitor", [&] { return b.proxy.visitors() == 0; });
}

TEST_CASE("no server: the visitor is sent away, and the proxy lives on") {
  nk::EventLoop loop;
  const std::uint16_t nobody = nk::local_port(nk::tcp_listen(0).get());
  ChaosProxy proxy(loop, 0, "127.0.0.1", nobody);
  for (int i = 0; i < 2; ++i) {
    End client{nk::tcp_connect("127.0.0.1", proxy.port()), "", false, false};
    until(loop, "the end of the connection", [&] {
      client.hear();
      return client.ended;
    });
  }
  CHECK_EQ(proxy.visitors(), std::size_t{0});
}

TEST_CASE("delay: later, but in order, also when the delay gets shorter") {
  Bench b;
  b.visit();
  b.order("delay 400");
  const auto start = Clock::now();
  b.client.say("slow ");
  until(b.loop, "a wait", [&] { return Clock::now() > start + 100ms; });
  b.server.hear();
  CHECK_EQ(b.server.heard, "");
  b.order("delay 0");                       // for what comes now, not for what waits already
  b.client.say("fast");
  b.hears(b.server, "slow fast");
  require(Clock::now() - start >= 400ms, "the first piece came before its time");
}

TEST_CASE("chop: small pieces, one millisecond apart") {
  Bench b;
  b.visit();
  b.order("chop 1");
  const auto start = Clock::now();
  const std::string half(150, 'x');
  b.client.say(half);
  turn(b.loop, 20ms);
  b.client.say(half);                       // stands behind the first half, not beside it
  b.hears(b.server, half + half);
  const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count();
  require(took >= 299, "300 pieces of 1 byte need at least 299 ms, but they took only " + std::to_string(took));
}

TEST_CASE("corrupt: each direction is counted on its own") {
  Bench b;
  b.visit();
  b.order("corrupt 5");
  b.client.say("aaaaaaaa");
  b.hears(b.server, "aaaa`aaa");            // a = 0x61 becomes 0x60 = `
  b.server.say("aaaaaaaa");
  b.hears(b.client, "aaaa`aaa");
}

TEST_CASE("stall: nothing passes, nothing ends, and later everything arrives") {
  Bench b;
  b.visit();
  b.order("stall");
  b.client.say("are you there?");
  End late_client, late_server;
  b.visit(late_client, late_server);        // new visitors are still let in
  late_client.say("me too");
  turn(b.loop, 300ms);
  b.server.hear();
  b.client.hear();
  CHECK_EQ(b.server.heard, "");
  CHECK_EQ(b.server.ended || b.client.ended, false);
  b.order("clear");
  b.hears(b.server, "are you there?");
  b.hears(late_server, "me too");
}

TEST_CASE("an end during a stall waits as well") {
  Bench b;
  b.visit();
  b.order("stall");
  b.client.say("goodbye");
  b.client.fd.reset();
  turn(b.loop, 200ms);
  b.server.hear();
  CHECK_EQ(b.server.ended, false);
  b.order("clear");
  b.hears(b.server, "goodbye");
  b.ends(b.server);
}

TEST_CASE("cut: a reset at both ends, and what was waiting is lost") {
  Bench b;
  b.visit();
  b.order("delay 60000");
  b.client.say("never arrives");
  turn(b.loop, 100ms);
  b.proxy.cut();
  CHECK_EQ(b.proxy.visitors(), std::size_t{0});
  b.ends(b.client);
  b.ends(b.server);
  require(b.client.reset, "the client should see a reset (ECONNRESET), not a polite end");
  require(b.server.reset, "the server should see a reset (ECONNRESET), not a polite end");
  CHECK_EQ(b.server.heard, "");
  b.order("clear");
  End again_client, again_server;
  b.visit(again_client, again_server);      // the proxy itself is fine
  again_client.say("back");
  b.hears(again_server, "back");
}

TEST_CASE("refuse: new visitors find a closed door, old ones stay; clear opens it again") {
  Bench b;
  b.visit();
  b.order("refuse");
  b.order("refuse");                        // twice is not a problem
  bool refused = false;
  try {
    nk::tcp_connect("127.0.0.1", b.proxy.port());
  } catch (const std::system_error& problem) {
    refused = problem.code().value() == ECONNREFUSED;
  }
  require(refused, "connect() should fail with \"Connection refused\"");
  b.client.say("still here");
  b.hears(b.server, "still here");
  b.order("clear");
  End client, server;
  b.visit(client, server);                  // the same port as before
  client.say("new");
  b.hears(server, "new");
}

TEST_CASE("too much waiting in one lane costs this visitor the connection, and nobody else") {
  Bench b;
  b.visit();
  End other_client, other_server;
  b.visit(other_client, other_server);
  b.order("stall");
  const std::string block(64 * 1024, 'x');
  const auto deadline = Clock::now() + 10s;
  while (b.proxy.visitors() == 2) {
    require(Clock::now() < deadline, "after more than 1 MiB in one lane, the visitor is still there");
    (void)::send(b.client.fd.get(), block.data(), block.size(), MSG_DONTWAIT | MSG_NOSIGNAL);
    b.loop.run_once(5ms);
  }
  other_client.say("fine");
  b.order("clear");
  b.hears(other_server, "fine");
}

TEST_CASE("orders: understood completely or not at all") {
  const Faults faults = changed(changed(Faults{}, "delay 200"), "chop 7");
  CHECK_EQ(faults.delay.count(), 200);
  CHECK_EQ(faults.chop, std::size_t{7});
  CHECK_EQ(changed(faults, "clear").delay.count(), 0);
  for (const char* bad : {"", "delay", "delay x", "delay 5 ", "delay -1", "delay 1000001", "stall 1", "Stall", "cut"}) {
    CHECK_THROWS(changed(Faults{}, bad), nk::ParseError);
  }
}

int main() {
  nk::set_log_level(nk::LogLevel::Error);   // the tests speak for themselves
  return nktest::run_all();
}
