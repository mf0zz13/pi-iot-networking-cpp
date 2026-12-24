// Can this Pi reach the internet? Asks a DNS server outside the house and shows the result.
//   green   an answer came back          red   no usable answer after three tries
//   yellow  asking right now
//
// usage: net_light [SERVER [PORT [ROUNDS]]]     stop it with the button, or after ROUNDS
// This file is finished. It works as soon as your nk/dns.hpp does.
#include <poll.h>

#include <chrono>
#include <iostream>
#include <optional>
#include <string>
#include <system_error>

#include "nk/bench.hpp"
#include "nk/dns.hpp"

using namespace std::chrono_literals;

// Any proper answer counts, even "no such name": somebody out there has answered us.
bool reachable(const std::string& server, std::uint16_t port) {
  for (int attempt = 1; attempt <= 3; ++attempt) {
    try {
      if (nk::dns_lookup(server, "example.com", nk::DnsType::A, 1s, port)) return true;
      std::cout << "try " << attempt << ": no answer" << std::endl;
    } catch (const nk::ParseError& error) {
      std::cout << "try " << attempt << ": damaged answer (" << error.what() << ")" << std::endl;
    } catch (const std::system_error& error) {
      // For example "Network is unreachable": there is no route, so do not wait for a timeout.
      std::cout << "try " << attempt << ": " << error.what() << std::endl;
      return false;
    }
  }
  return false;
}

int main(int argc, char** argv) {
  try {
    const std::string server = argc > 1 ? argv[1] : "1.1.1.1";
    const int port = argc > 2 ? std::stoi(argv[2]) : 53;
    int rounds_left = argc > 3 ? std::stoi(argv[3]) : -1;   // negative: no limit
    if (port < 1 || port > 65535) throw std::invalid_argument("the port must be 1 to 65535");

    nk::Bench bench = nk::open_bench();
    std::optional<bool> shown;   // empty: nothing shown yet
    while (rounds_left != 0) {
      bench.yellow->set(true);
      const bool now = reachable(server, static_cast<std::uint16_t>(port));
      bench.yellow->set(false);
      if (now != shown) {   // report changes only
        bench.green->set(now);
        bench.red->set(!now);
        std::cout << (now ? "internet reachable" : "internet NOT reachable") << std::endl;
        shown = now;
      }
      if (rounds_left > 0 && --rounds_left == 0) break;

      // Ten seconds until the next question. The button ends the wait and the program.
      pollfd waiter{bench.button->fd(), POLLIN, 0};
      if (::poll(&waiter, 1, 10'000) > 0) {
        const auto event = bench.button->read_event();
        if (event && event->pressed) break;
      }
    }
    bench.green->set(false);
    bench.red->set(false);
    std::cout << "lights off\n";
  } catch (const std::exception& error) {
    std::cerr << "net_light: " << error.what() << "\n";
    return 1;
  }
}
