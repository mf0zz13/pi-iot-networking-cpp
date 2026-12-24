// Lab 13 — GIVEN. Starts the switchboard. It runs until Ctrl-C.
//   lab_switchboard [port] [bind-address]      default: 5132 127.0.0.1
// Simulation (NK_SIM=1): Enter presses the button.
#include <unistd.h>

#include <cstdint>
#include <iostream>
#include <string>
#include <system_error>
#include <utility>

#include "nk/bench.hpp"
#include "nk/event_loop.hpp"
#include "nk/tcp_server.hpp"
#include "switchboard.hpp"

// Without a real button, the keyboard is one more descriptor in the loop.
void add_keyboard(nk::EventLoop& loop, nk::Bench& bench) {
  constexpr int keyboard = 0;
  try {
    loop.add(keyboard, EPOLLIN, [&loop, &bench](std::uint32_t) {
      char text[64];
      if (::read(keyboard, text, sizeof text) <= 0) return loop.remove(keyboard);
      auto& fake = static_cast<nk::FakeInput&>(*bench.button);   // safe: the bench is simulated
      fake.press();
      fake.release();
    });
  } catch (const std::system_error&) {   // epoll does not accept plain files or /dev/null
    std::cerr << "no keyboard: the simulated button stays quiet\n";
  }
}

int main(int argc, char** argv) {
  try {
    const auto port = static_cast<std::uint16_t>(argc > 1 ? std::stoi(argv[1]) : 5132);
    const std::string bind_address = argc > 2 ? argv[2] : "127.0.0.1";

    nk::Bench bench = nk::open_bench();
    nk::EventLoop loop;
    nk::UniqueFd listener = nk::tcp_listen(port, bind_address);
    std::cout << "Listening on " << bind_address << ":" << nk::local_port(listener.get()) << std::endl;
    if (bench.simulated) add_keyboard(loop, bench);
    Switchboard board(loop, bench, std::move(listener));
    loop.run();
  } catch (const std::exception& problem) {
    std::cerr << "switchboard: " << problem.what() << "\n";
    return 1;
  }
}
