// Looks at the button on GPIO23 ten times a second, for ten seconds, and prints what changes.
//   button_level          the voltage as it is: 1 is high, 0 is low
//   button_level turned   turned round by the kernel: 1 is pressed, 0 is not
#include <fcntl.h>
#include <linux/gpio.h>
#include <sys/ioctl.h>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string_view>
#include <system_error>
#include <thread>

#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

// NK_SIM=1 means: keep away from real pins. This program has no pretend ones, so it has to stop.
bool simulated() {
  const char* value = std::getenv("NK_SIM");
  return value != nullptr && std::string_view(value) == "1";
}

nk::UniqueFd request_button(bool turned) {
  const nk::UniqueFd chip(open("/dev/gpiochip0", O_RDWR | O_CLOEXEC));
  if (!chip) nk::throw_errno("open /dev/gpiochip0");
  gpio_v2_line_request request{};
  request.offsets[0] = 23;
  request.num_lines = 1;
  request.config.flags = GPIO_V2_LINE_FLAG_INPUT | GPIO_V2_LINE_FLAG_BIAS_PULL_UP;
  if (turned) request.config.flags |= GPIO_V2_LINE_FLAG_ACTIVE_LOW;
  if (ioctl(chip.get(), GPIO_V2_GET_LINE_IOCTL, &request) < 0) nk::throw_errno("request GPIO23");
  return nk::UniqueFd(request.fd);
}

int read_value(int line_fd) {
  gpio_v2_line_values values{};
  values.mask = 1;  // "I ask about the first line of my request"
  if (ioctl(line_fd, GPIO_V2_LINE_GET_VALUES_IOCTL, &values) < 0) nk::throw_errno("read GPIO23");
  return (values.bits & 1) != 0 ? 1 : 0;
}

int main(int argc, char** argv) {
  if (simulated()) {
    std::cerr << "button_level: NK_SIM=1 is set, and this program needs real pins\n";
    return 2;
  }
  try {
    const nk::UniqueFd button = request_button(argc > 1 && std::string_view(argv[1]) == "turned");
    std::this_thread::sleep_for(std::chrono::milliseconds(10));  // the spring is weak: give it a moment
    int last = read_value(button.get());
    std::cout << "at the start: " << last << std::endl;
    for (int look = 0; look < 100; ++look) {
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
      const int now = read_value(button.get());
      if (now != last) std::cout << "now: " << now << std::endl;
      last = now;
    }
    std::cout << "looked 100 times\n";
  } catch (const std::system_error& e) {
    std::cerr << "button_level: " << e.what() << "\n";
    return 1;
  }
  return 0;
}
