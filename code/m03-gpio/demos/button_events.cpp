// Prints every press and release of the button on GPIO23, with the time since the last one.
//   button_events                with 5 ms of debouncing
//   button_events MILLISECONDS   with this time; 0 is raw: see the contacts bounce
#include <fcntl.h>
#include <linux/gpio.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string_view>

#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

// NK_SIM=1 means: keep away from real pins. This program has no pretend ones, so it has to stop.
bool simulated() {
  const char* value = std::getenv("NK_SIM");
  return value != nullptr && std::string_view(value) == "1";
}

// The whole text must be a number of milliseconds, at most one minute. Otherwise: nothing.
std::optional<std::uint32_t> parse_ms(std::string_view text) {
  std::uint32_t value = 0;
  const char* end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, value);
  if (result.ec != std::errc{} || result.ptr != end || value > 60'000) return std::nullopt;
  return value;
}

nk::UniqueFd request_button(unsigned line, std::uint32_t debounce_ms) {
  const nk::UniqueFd chip(open("/dev/gpiochip0", O_RDWR | O_CLOEXEC));
  if (!chip) nk::throw_errno("open /dev/gpiochip0");
  gpio_v2_line_request request{};
  request.offsets[0] = line;
  request.num_lines = 1;
  request.config.flags = GPIO_V2_LINE_FLAG_INPUT | GPIO_V2_LINE_FLAG_BIAS_PULL_UP |
                         GPIO_V2_LINE_FLAG_ACTIVE_LOW | GPIO_V2_LINE_FLAG_EDGE_RISING |
                         GPIO_V2_LINE_FLAG_EDGE_FALLING;
  if (debounce_ms > 0) {
    request.config.num_attrs = 1;       // one extra setting...
    request.config.attrs[0].mask = 1;   // ...for the first line of the request
    request.config.attrs[0].attr.id = GPIO_V2_LINE_ATTR_ID_DEBOUNCE;
    request.config.attrs[0].attr.debounce_period_us = debounce_ms * 1000;
  }
  if (ioctl(chip.get(), GPIO_V2_GET_LINE_IOCTL, &request) < 0) nk::throw_errno("request button");
  return nk::UniqueFd(request.fd);
}

int main(int argc, char** argv) {
  if (simulated()) {
    std::cerr << "button_events: NK_SIM=1 is set, and this program needs real pins\n";
    return 2;
  }
  const std::optional<std::uint32_t> debounce_ms = parse_ms(argc > 1 ? argv[1] : "5");
  if (!debounce_ms) {
    std::cerr << "usage: button_events [MILLISECONDS]   from 0 to 60000\n";
    return 2;
  }
  try {
    const nk::UniqueFd button = request_button(23, *debounce_ms);
    std::cout << "press the button; 10 quiet seconds end the program" << std::endl;
    std::uint64_t previous_ns = 0;
    for (;;) {
      pollfd waiter{button.get(), POLLIN, 0};
      const int ready = poll(&waiter, 1, 10'000);  // sleep until an event, or 10,000 ms
      if (ready < 0) nk::throw_errno("poll");
      if (ready == 0) break;  // the time ran out
      if ((waiter.revents & POLLIN) == 0) throw std::runtime_error("the line brings no more events");

      gpio_v2_line_event event{};
      const ssize_t got = read(button.get(), &event, sizeof event);
      if (got < 0) nk::throw_errno("read event");
      if (got != sizeof event) throw std::runtime_error("read event: not a whole event");
      const bool pressed = event.id == GPIO_V2_LINE_EVENT_RISING_EDGE;
      const double gap_ms =
          previous_ns == 0 ? 0.0 : static_cast<double>(event.timestamp_ns - previous_ns) / 1e6;
      previous_ns = event.timestamp_ns;
      std::cout << (pressed ? "pressed " : "released") << std::fixed << std::setprecision(3)
                << std::setw(12) << gap_ms << " ms later" << std::endl;
    }
    std::cout << "done\n";
  } catch (const std::exception& e) {
    std::cerr << "button_events: " << e.what() << "\n";
    return 1;
  }
  return 0;
}
