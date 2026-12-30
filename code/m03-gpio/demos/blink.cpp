// Blinks the red LED with nothing between us and the kernel: open, ioctl, close.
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

int main() {
  if (simulated()) {
    std::cerr << "blink: NK_SIM=1 is set, and this program needs real pins\n";
    return 2;
  }
  try {
    // 1. Open the chip. This gives us somebody to ask, not a pin.
    const nk::UniqueFd chip(open("/dev/gpiochip0", O_RDWR | O_CLOEXEC));
    if (!chip) nk::throw_errno("open /dev/gpiochip0");

    // 2. Fill in the form, and ask for one line.
    gpio_v2_line_request request{};  // {} sets every field to zero, the unused ones too
    request.offsets[0] = 17;
    request.num_lines = 1;
    request.config.flags = GPIO_V2_LINE_FLAG_OUTPUT;
    constexpr std::string_view name = "blink";
    name.copy(request.consumer, sizeof request.consumer - 1);
    if (ioctl(chip.get(), GPIO_V2_GET_LINE_IOCTL, &request) < 0) nk::throw_errno("request GPIO17");

    // 3. The kernel wrote a new descriptor into the form. It stands for our line.
    const nk::UniqueFd red(request.fd);
    std::cout << "chip is descriptor " << chip.get() << ", GPIO17 is descriptor " << red.get()
              << "\n";

    // 4. Use the line.
    for (int i = 0; i < 10; ++i) {
      gpio_v2_line_values values{};
      values.mask = 1;                    // "I am talking about the first line of my request"
      values.bits = (i % 2 == 0) ? 1 : 0;  // "and it should be this"
      if (ioctl(red.get(), GPIO_V2_LINE_SET_VALUES_IOCTL, &values) < 0) nk::throw_errno("set GPIO17");
      std::this_thread::sleep_for(std::chrono::milliseconds(300));
    }
    std::cout << "ten changes, and the last one was off\n";
  } catch (const std::system_error& e) {
    std::cerr << "blink: " << e.what() << "\n";
    return 1;
  }
  return 0;
}
