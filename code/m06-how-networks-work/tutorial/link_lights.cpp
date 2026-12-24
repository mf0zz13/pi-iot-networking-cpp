// Three LEDs that show how far a reading could travel from this Pi.
//   red    no link: the cable is out, or Wi-Fi is not connected
//   yellow link, but no router known yet
//   green  link and router: packets can leave the house
//
// usage: link_lights INTERFACE [SECONDS]      stop it with the button, or after SECONDS
#include <poll.h>

#include <charconv>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>

#include "nk/bench.hpp"

enum class LinkState { NoLink, NoRouter, Ready };

std::string describe(LinkState state) {
  switch (state) {
    case LinkState::NoLink: return "no link";
    case LinkState::NoRouter: return "link, but no router";
    case LinkState::Ready: return "link and router";
  }
  return "?";
}

// carrier is "1" when a signal arrives. Reading it fails when the interface is switched off or
// does not exist; for our purpose that is the same as no link.
bool has_carrier(const std::string& interface) {
  std::ifstream file("/sys/class/net/" + interface + "/carrier");
  int value = 0;
  return file >> value && value == 1;
}

std::optional<std::uint32_t> parse_hex(std::string_view text) {
  std::uint32_t value = 0;
  const char* const end = text.data() + text.size();
  const auto [stopped_at, error] = std::from_chars(text.data(), end, value, 16);
  if (error != std::errc{} || stopped_at != end) return std::nullopt;
  return value;
}

// Does this interface have a default route? Column 1 is the interface, column 2 the
// destination, column 4 the flags. Flag bit 0x2 means "goes through a gateway".
bool has_router(const std::string& interface) {
  std::ifstream table("/proc/net/route");
  std::string line;
  std::getline(table, line);
  while (std::getline(table, line)) {
    std::istringstream columns(line);
    std::string name, destination, gateway, flags;
    columns >> name >> destination >> gateway >> flags;
    if (name == interface && destination == "00000000" && (parse_hex(flags).value_or(0) & 0x2) != 0) {
      return true;
    }
  }
  return false;
}

LinkState check(const std::string& interface) {
  if (!has_carrier(interface)) return LinkState::NoLink;
  if (!has_router(interface)) return LinkState::NoRouter;
  return LinkState::Ready;
}

void show(nk::Bench& bench, LinkState state) {
  bench.red->set(state == LinkState::NoLink);
  bench.yellow->set(state == LinkState::NoRouter);
  bench.green->set(state == LinkState::Ready);
}

int main(int argc, char** argv) {
  if (argc < 2) {
    std::cerr << "usage: link_lights INTERFACE [SECONDS]\n";
    return 2;
  }
  const std::string interface = argv[1];
  int seconds_left = -1;   // negative: no limit
  if (argc > 2) {
    const std::string_view text = argv[2];
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), seconds_left);
    if (error != std::errc{} || end != text.data() + text.size() || seconds_left < 0) {
      std::cerr << "SECONDS must be a whole number\n";
      return 2;
    }
  }

  try {
    nk::Bench bench = nk::open_bench();
    std::optional<LinkState> shown;   // empty: nothing shown yet

    while (seconds_left != 0) {
      const LinkState now = check(interface);
      if (now != shown) {   // report changes only
        show(bench, now);
        std::cout << interface << ": " << describe(now) << std::endl;
        shown = now;
      }

      // Wait up to one second for the button. The wait is also our pause between two looks.
      pollfd waiter{bench.button->fd(), POLLIN, 0};
      if (::poll(&waiter, 1, 1000) > 0) {
        const auto event = bench.button->read_event();
        if (event && event->pressed) break;
      }
      if (seconds_left > 0) --seconds_left;
    }

    bench.red->set(false);
    bench.yellow->set(false);
    bench.green->set(false);
    std::cout << "lights off\n";
  } catch (const std::system_error& error) {
    std::cerr << "link_lights: " << error.what() << "\n";
    return 1;
  }
}
