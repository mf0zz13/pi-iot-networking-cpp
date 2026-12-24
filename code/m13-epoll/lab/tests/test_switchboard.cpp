// The payoff: the button and the TCP clients in one loop, in one thread.
#include <cstdlib>
#include <iostream>
#include <optional>
#include <string>

#include "helpers.hpp"
#include "nk/bench.hpp"
#include "switchboard.hpp"

namespace {
// The switchboard and the fake LEDs report every change. Not here, or the log gets very long.
struct Quiet {
  std::streambuf* const out = std::cout.rdbuf(nullptr);
  std::streambuf* const err = std::cerr.rdbuf(nullptr);
  ~Quiet() {
    std::cout.rdbuf(out);
    std::cerr.rdbuf(err);
  }
};

struct Setup {
  Quiet quiet;
  nk::Bench bench = nk::open_bench();
  nk::EventLoop loop;
  std::uint16_t port = 0;
  std::optional<Switchboard> board;

  Setup() {
    nk::UniqueFd listener = nk::tcp_listen(0);
    port = nk::local_port(listener.get());
    board.emplace(loop, bench, std::move(listener));
  }
  nk::FakeInput& button() { return static_cast<nk::FakeInput&>(*bench.button); }

  // Connects, and reads the greeting.
  nk::UniqueFd join(const std::string& greeting) {
    nk::UniqueFd client = nk::tcp_connect("127.0.0.1", port);
    nk::set_io_timeout(client.get(), 2s);
    settle(loop);
    CHECK_EQ(receive(client.get()), greeting);
    return client;
  }
};
}  // namespace

TEST_CASE("clients come, ask and go; the green LED shows it") {
  Setup s;
  nk::UniqueFd ann = s.join("lamp off\n");
  CHECK(s.bench.green->get());
  const nk::UniqueFd ben = s.join("lamp off\n");
  nk::send_all(ann.get(), nk::as_bytes("wh"));   // half a command
  settle(s.loop);
  nk::send_all(ann.get(), nk::as_bytes("o\r\nwhat?\n"));
  settle(s.loop);
  CHECK_EQ(receive(ann.get()), "online 2\nERR say on, off, who or quit\n");
  ann.reset();
  nk::send_all(ben.get(), nk::as_bytes("quit\nwho\n"));
  settle(s.loop);
  CHECK_EQ(receive(ben.get()), "bye\n");
  CHECK_EQ(s.board->clients(), 0u);
  CHECK(!s.bench.green->get());
}

TEST_CASE("TODO 9: a press switches the lamp and everybody hears it; letting go does nothing") {
  Setup s;
  const nk::UniqueFd ann = s.join("lamp off\n"), ben = s.join("lamp off\n");
  s.button().press();
  settle(s.loop);
  require(s.bench.yellow->get(), "the button was pressed, but the yellow LED is off");
  CHECK_EQ(receive(ann.get()), "lamp on (button)\n");
  CHECK_EQ(receive(ben.get()), "lamp on (button)\n");
  s.button().release();
  settle(s.loop);
  require(s.bench.yellow->get(), "letting go of the button switched the lamp: look at event->pressed");
  s.button().press();
  settle(s.loop);
  CHECK(!s.bench.yellow->get());
  CHECK_EQ(receive(ann.get()), "lamp off (button)\n");
}

TEST_CASE("TODO 9: network and button share one lamp") {
  Setup s;
  const nk::UniqueFd ann = s.join("lamp off\n");
  nk::send_all(ann.get(), nk::as_bytes("on\n"));
  settle(s.loop);
  CHECK(s.bench.yellow->get());
  CHECK(receive(ann.get()).starts_with("lamp on (client "));
  s.button().press();   // the lamp is on, so a press switches it OFF
  settle(s.loop);
  require(!s.bench.yellow->get(), "the lamp was on, so a press must switch it off, whoever switched it on");
  CHECK_EQ(receive(ann.get()), "lamp off (button)\n");
}

TEST_CASE("TODO 9: a client that never reads does not hold up the button or the others") {
  Setup s;
  const nk::UniqueFd stuck = s.join("lamp off\n"), ann = s.join("lamp off\n");
  // A small receive buffer, so that the kernel hides the problem for a shorter time.
  const int small = 4096;
  ::setsockopt(stuck.get(), SOL_SOCKET, SO_RCVBUF, &small, sizeof small);
  std::size_t heard = 0;
  int presses = 0;
  while (s.board->clients() == 2 && presses < 1'000'000) {
    for (int i = 0; i < 200; ++i, ++presses) {
      s.button().press();
      s.button().release();
      s.loop.run_once(0ms);
    }
    heard += receive(ann.get()).size();
  }
  require(s.board->clients() == 1, "the stuck client should have been dropped");
  s.button().press();
  settle(s.loop);
  require(heard > 0 && s.board->clients() == 1, "the other client should still be connected");
}

TEST_CASE("an endless line is refused, and only that client goes") {
  Setup s;
  const nk::UniqueFd ann = s.join("lamp off\n"), bad = s.join("lamp off\n");
  nk::send_all(bad.get(), nk::as_bytes(std::string(500, 'x')));
  settle(s.loop);
  CHECK_EQ(receive(bad.get()), "ERR line too long\n");
  CHECK_EQ(s.board->clients(), 1u);
}

int main() {
  ::setenv("NK_SIM", "1", 1);   // fake pins, also on a Pi
  return nktest::run_all();
}
