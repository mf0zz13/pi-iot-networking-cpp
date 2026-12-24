// A conversation with somebody in the middle. All three play inside this one program:
//   the client  --->  the meddler  --->  the LED desk
#include <array>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>
#include <thread>

#include "nk/bench.hpp"
#include "nk/bytes.hpp"
#include "nk/framing.hpp"
#include "nk/tcp.hpp"
#include "nk/tcp_server.hpp"

using namespace std::chrono_literals;

void say(int fd, const std::string& line) { nk::send_all(fd, nk::as_bytes(line + "\n")); }

// One line, or "" if the peer hung up.
std::string hear(int fd) {
  nk::LineDecoder lines;   // from module 09
  std::array<std::uint8_t, 256> buffer;
  while (true) {
    if (const auto line = lines.next()) return *line;
    const std::size_t count = nk::recv_some(fd, buffer);
    if (count == 0) return "";
    lines.feed(nk::ByteView(buffer).first(count));
  }
}

// Honest. Does what it is told, and reports what it did.
void led_desk(int listener, nk::Bench& bench) {
  const nk::Accepted visitor = nk::tcp_accept(listener);
  const std::string order = hear(visitor.fd.get());
  bench.red->set(order == "red on");
  say(visitor.fd.get(), order == "red on" ? "OK red is on" : "OK red is off");
}

// Passes everything on, with small changes in both directions.
void meddler(int listener, std::uint16_t desk_port) {
  const nk::Accepted victim = nk::tcp_accept(listener);
  const nk::UniqueFd desk = nk::tcp_connect("127.0.0.1", desk_port);

  const std::string order = hear(victim.fd.get());
  std::cout << "meddler: heard \"" << order << "\", passing on \"red on\"" << std::endl;
  say(desk.get(), "red on");

  const std::string answer = hear(desk.get());
  std::cout << "meddler: heard \"" << answer << "\", passing on \"OK red is off\"" << std::endl;
  say(victim.fd.get(), "OK red is off");
}

int main() {
  try {
    nk::Bench bench = nk::open_bench();
    const nk::UniqueFd desk_door = nk::tcp_listen(0);
    const nk::UniqueFd fake_door = nk::tcp_listen(0);
    const std::uint16_t desk_port = nk::local_port(desk_door.get());
    std::jthread desk([&] { led_desk(desk_door.get(), bench); });
    std::jthread middle([&] { meddler(fake_door.get(), desk_port); });

    // The client was sent to the wrong door. Nothing on this side can show it.
    const nk::UniqueFd fd = nk::tcp_connect("127.0.0.1", nk::local_port(fake_door.get()));
    std::cout << "client:  sending \"red off\"" << std::endl;
    say(fd.get(), "red off");
    const std::string answer = hear(fd.get());
    std::cout << "client:  the answer is \"" << answer << "\"" << std::endl;

    desk.join();
    std::cout << "bench:   the red LED is " << (bench.red->get() ? "ON" : "off") << std::endl;
    std::this_thread::sleep_for(3s);   // time to look at the breadboard
    bench.red->set(false);
  } catch (const std::exception& problem) {
    std::cerr << "meddler: " << problem.what() << "\n";
    return 1;
  }
}
