// Lab 08: control the breadboard LEDs over the network, one client at a time.
//   led_server [PORT [ADDRESS [IDLE_SECONDS]]]      without arguments: 5050 127.0.0.1 30
#include <charconv>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

#include "led_session.hpp"
#include "nk/bench.hpp"
#include "nk/tcp_server.hpp"

// Accepts clients for ever and serves them one after the other.
void serve_forever(int listener, nk::Bench& bench, std::chrono::seconds idle) {
  while (true) {
    // Outside the try: if accepting itself fails, the server is broken and must say so.
    const nk::Accepted client = nk::tcp_accept(listener);
    const std::string peer = client.peer.to_string();
    std::cout << peer << " connected" << std::endl;
    try {
      serve_client(client.fd.get(), bench, idle);
      std::cout << peer << " finished" << std::endl;
    } catch (const std::exception& problem) {
      std::cout << peer << " dropped: " << problem.what() << std::endl;
    }
  }
}

// GIVEN. The whole text must be a number in this range.
int parse_number(std::string_view text, int lowest, int highest) {
  int value = 0;
  const char* const end = text.data() + text.size();
  const auto [stopped_at, error] = std::from_chars(text.data(), end, value);
  if (error != std::errc{} || stopped_at != end || value < lowest || value > highest) {
    throw std::invalid_argument("\"" + std::string(text) + "\" is not a number from " +
                                std::to_string(lowest) + " to " + std::to_string(highest));
  }
  return value;
}

// GIVEN. The tests read the line "Listening on ADDRESS:PORT", so do not change it.
int main(int argc, char** argv) {
  try {
    const int port = argc > 1 ? parse_number(argv[1], 0, 65535) : 5050;
    const std::string bind_address = argc > 2 ? argv[2] : "127.0.0.1";
    const std::chrono::seconds idle(argc > 3 ? parse_number(argv[3], 1, 3600) : 30);

    nk::Bench bench = nk::open_bench();
    const nk::UniqueFd listener = nk::tcp_listen(static_cast<std::uint16_t>(port), bind_address);
    if (bind_address != "127.0.0.1") {
      std::cerr << "WARNING: no password and no encryption. Anyone who can reach " << bind_address
                << " can switch these LEDs.\n";
    }
    // The same lookup as in tcp_listen, but with the port that the socket really has.
    const std::uint16_t real_port = nk::local_port(listener.get());
    std::cout << "Listening on " << nk::resolve(bind_address, real_port, SOCK_STREAM).front().to_string() << std::endl;
    serve_forever(listener.get(), bench, idle);
  } catch (const std::exception& problem) {
    std::cerr << "led_server: " << problem.what() << "\n";
    return 1;
  }
}
