// link_lights: three LEDs show how far a reading could travel from this Pi.
//   red    no link: no signal, or the interface is switched off
//   yellow link, but no default route through a router
//   green  link, and a default route through a router
//
//   link_lights INTERFACE [SECONDS]      stop it with the button, or after SECONDS
#include <poll.h>

#include <cerrno>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <exception>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

#include "nk/bench.hpp"

using namespace std::chrono_literals;
using std::chrono::steady_clock;

// carrier is "1" when a signal arrives. Reading it fails when the interface is switched off or
// does not exist; for our purpose that is the same as no link.
bool has_link(const std::string& interface) {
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
// destination, column 4 the flags, column 8 the mask. Only 0.0.0.0 with an empty mask is
// "everything else". Flag bit 0x2 means "goes through a gateway".
bool has_router(const std::string& interface) {
  std::ifstream table("/proc/net/route");
  std::string line;
  std::getline(table, line);   // column titles
  while (std::getline(table, line)) {
    std::istringstream columns(line);
    std::string name, destination, gateway, flags, skipped, mask;
    columns >> name >> destination >> gateway >> flags >> skipped >> skipped >> skipped >> mask;
    const bool everything_else = destination == "00000000" && mask == "00000000";
    const bool through_gateway = (parse_hex(flags).value_or(0) & 0x2) != 0;
    if (name == interface && everything_else && through_gateway) return true;
  }
  return false;
}

enum class LinkState { NoLink, NoRouter, Ready };

std::string describe(LinkState state) {
  switch (state) {
    case LinkState::NoLink: return "no link";
    case LinkState::NoRouter: return "link, but no router";
    case LinkState::Ready: return "link and router";
  }
  return "?";
}

LinkState check(const std::string& interface) {
  if (!has_link(interface)) return LinkState::NoLink;
  if (!has_router(interface)) return LinkState::NoRouter;
  return LinkState::Ready;
}

void show(nk::Bench& bench, LinkState state) {
  bench.red->set(state == LinkState::NoLink);
  bench.yellow->set(state == LinkState::NoRouter);
  bench.green->set(state == LinkState::Ready);
}

// Leaves the breadboard dark when the program ends, also after an exception.
class DarkAtTheEnd {
 public:
  explicit DarkAtTheEnd(nk::Bench& bench) : bench_(bench) {}
  ~DarkAtTheEnd() {
    try {
      bench_.red->set(false);
      bench_.yellow->set(false);
      bench_.green->set(false);
    } catch (const std::exception&) {
      // a destructor must not throw
    }
  }
  DarkAtTheEnd(const DarkAtTheEnd&) = delete;
  DarkAtTheEnd& operator=(const DarkAtTheEnd&) = delete;

 private:
  nk::Bench& bench_;
};

// Waits for the button, but not longer than until `end`. This is also our pause between two looks.
bool pressed_before(steady_clock::time_point end, nk::InputPin& button) {
  for (;;) {
    const auto left = std::chrono::ceil<std::chrono::milliseconds>(end - steady_clock::now());
    if (left <= 0ms) return false;
    pollfd waiter{button.fd(), POLLIN, 0};
    const int ready = ::poll(&waiter, 1, static_cast<int>(left.count()));
    if (ready < 0 && errno != EINTR) nk::throw_errno("poll");
    if (ready <= 0) continue;   // interrupted, or the time is over: work out again what is left
    if ((waiter.revents & POLLIN) == 0) throw std::runtime_error("the button can't be read any more");
    const auto event = button.read_event();
    if (event && event->pressed) return true;
  }
}

int parse_seconds(std::string_view text) {
  int seconds = 0;
  const char* const end = text.data() + text.size();
  const auto [stopped_at, error] = std::from_chars(text.data(), end, seconds);
  if (error != std::errc{} || stopped_at != end || seconds < 1) {
    throw std::invalid_argument("give the number of seconds, such as 30");
  }
  return seconds;
}

// Without a number of seconds it runs until the button is pressed.
void run(const std::string& interface, std::optional<int> seconds) {
  nk::Bench bench = nk::open_bench();
  const DarkAtTheEnd guard(bench);
  std::optional<LinkState> shown;   // empty: nothing shown yet

  auto next_look = steady_clock::now();
  for (int i = 0; !seconds || i < *seconds; ++i) {
    const LinkState now = check(interface);
    if (now != shown) {   // report changes only
      show(bench, now);
      std::cout << interface << ": " << describe(now) << std::endl;
      shown = now;
    }
    next_look += 1s;
    if (pressed_before(next_look, *bench.button)) break;
  }
}

int main(int argc, char** argv) {
  if (argc < 2) {
    std::cerr << "usage: link_lights INTERFACE [SECONDS]\n";
    return 2;
  }
  try {
    std::optional<int> seconds;
    if (argc > 2) seconds = parse_seconds(argv[2]);
    run(argv[1], seconds);
  } catch (const std::exception& problem) {
    std::cerr << "link_lights: " << problem.what() << "\n";
    return 1;
  }
}
