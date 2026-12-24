// Lab 08 — control the breadboard LEDs over the network, one client at a time.
//   led_server [port] [bind-address] [idle-seconds]      default: 5050 127.0.0.1 30
#include <chrono>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>

#include "led_session.hpp"
#include "nk/bench.hpp"
#include "nk/tcp_server.hpp"

// Accepts clients for ever and serves them one after the other.
void serve_forever(int listener, nk::Bench& bench, std::chrono::seconds idle) {
  while (true) {
    // Outside the try: if accepting itself fails, the server is broken and must say so.
    const nk::Accepted client = nk::tcp_accept(listener);
    std::cout << client.peer.to_string() << " connected" << std::endl;
    try {
      serve_client(client.fd.get(), bench, idle);
      std::cout << client.peer.to_string() << " finished" << std::endl;
    } catch (const std::exception& problem) {
      std::cout << client.peer.to_string() << " dropped: " << problem.what() << std::endl;
    }
  }
}

// GIVEN. The tests read the line "Listening on ADDRESS:PORT", so do not change it.
int main(int argc, char** argv) {
  try {
    const int port = argc > 1 ? std::stoi(argv[1]) : 5050;
    const std::string bind_address = argc > 2 ? argv[2] : "127.0.0.1";
    const std::chrono::seconds idle(argc > 3 ? std::stoi(argv[3]) : 30);
    if (port < 0 || port > 65535) throw std::invalid_argument("the port must be 0 to 65535");

    nk::Bench bench = nk::open_bench();
    const nk::UniqueFd listener = nk::tcp_listen(static_cast<std::uint16_t>(port), bind_address);
    if (bind_address != "127.0.0.1") {
      std::cerr << "WARNING: no password and no encryption. Anyone who can reach " << bind_address
                << " can switch these LEDs.\n";
    }
    std::cout << "Listening on " << bind_address << ":" << nk::local_port(listener.get()) << std::endl;
    serve_forever(listener.get(), bench, idle);
  } catch (const std::exception& problem) {
    std::cerr << "led_server: " << problem.what() << "\n";
    return 1;
  }
}
