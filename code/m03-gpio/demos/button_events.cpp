// Prints every press and release of the button on GPIO23, with the time since the last one.
//   button_events        with 5 ms of debouncing
//   button_events 0      raw: see the contacts bounce
#include <fcntl.h>
#include <linux/gpio.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <string>
#include <system_error>

#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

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
  try {
    const nk::UniqueFd button =
        request_button(23, argc > 1 ? static_cast<std::uint32_t>(std::stoul(argv[1])) : 5);
    std::cout << "press the button; 10 quiet seconds end the program" << std::endl;
    std::uint64_t previous_ns = 0;
    for (;;) {
      pollfd waiter{button.get(), POLLIN, 0};
      const int ready = poll(&waiter, 1, 10'000);  // sleep until an event, or 10,000 ms
      if (ready < 0) nk::throw_errno("poll");
      if (ready == 0) break;  // the time ran out

      gpio_v2_line_event event{};
      if (read(button.get(), &event, sizeof event) < 0) nk::throw_errno("read event");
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
