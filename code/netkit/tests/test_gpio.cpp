#include "nk/gpio.hpp"

#include <cstdarg>
#include <cstring>

#include "nktest.hpp"

using namespace std::chrono_literals;

// The program's own ioctl() wins over the one in the C library. So this test can play the
// kernel: it checks what the header asks for, and a pipe takes the place of the GPIO line.
static gpio_v2_line_request last_request;
static bool level = false;
static nk::UniqueFd kernel_side;
extern "C" int ioctl(int, unsigned long command, ...) noexcept {
  va_list args;
  va_start(args, command);
  void* argument = va_arg(args, void*);
  va_end(args);
  if (command == GPIO_V2_GET_LINE_IOCTL) {
    auto* request = static_cast<gpio_v2_line_request*>(argument);
    if (request->offsets[0] == 99) {
      errno = EINVAL;
      return -1;
    }
    int ends[2];
    if (::pipe(ends) < 0) return -1;
    request->fd = ends[0];
    kernel_side.reset(ends[1]);
    last_request = *request;
    return 0;
  }
  auto* values = static_cast<gpio_v2_line_values*>(argument);
  if (command == GPIO_V2_LINE_SET_VALUES_IOCTL && values->mask == 1) level = values->bits & 1;
  if (command == GPIO_V2_LINE_GET_VALUES_IOCTL && values->mask == 1) values->bits = level;
  return 0;
}

TEST_CASE("GpioOutput asks for one output line and drives it") {
  nk::GpioOutput led(17, "/dev/null");
  CHECK_EQ(last_request.offsets[0], 17u);
  CHECK_EQ(last_request.num_lines, 1u);
  CHECK_EQ(last_request.config.flags, static_cast<__u64>(GPIO_V2_LINE_FLAG_OUTPUT));
  CHECK_EQ(std::string(last_request.consumer), "netkit");
  led.set(true);
  CHECK(led.get());
  led.set(false);
  CHECK(!led.get());
}

TEST_CASE("GpioInput asks for pull-up, active-low, both edges and debounce") {
  nk::GpioInput button(23, 7ms, "/dev/null");
  CHECK_EQ(last_request.config.flags,
           static_cast<__u64>(GPIO_V2_LINE_FLAG_INPUT | GPIO_V2_LINE_FLAG_BIAS_PULL_UP | GPIO_V2_LINE_FLAG_ACTIVE_LOW |
                              GPIO_V2_LINE_FLAG_EDGE_RISING | GPIO_V2_LINE_FLAG_EDGE_FALLING));
  CHECK_EQ(last_request.config.num_attrs, 1u);
  CHECK_EQ(last_request.config.attrs[0].mask, __u64{1});
  CHECK_EQ(last_request.config.attrs[0].attr.id, static_cast<__u32>(GPIO_V2_LINE_ATTR_ID_DEBOUNCE));
  CHECK_EQ(last_request.config.attrs[0].attr.debounce_period_us, 7000u);
  level = true;
  CHECK(button.pressed());

  CHECK(!button.read_event());
  gpio_v2_line_event event{};
  event.id = GPIO_V2_LINE_EVENT_RISING_EDGE;
  event.timestamp_ns = 123;
  CHECK(::write(kernel_side.get(), &event, sizeof event) == sizeof event);
  event.id = GPIO_V2_LINE_EVENT_FALLING_EDGE;
  CHECK(::write(kernel_side.get(), &event, sizeof event) == sizeof event);
  const auto down = button.read_event();
  CHECK(down && down->pressed && down->timestamp_ns == 123);
  const auto up = button.read_event();
  CHECK(up && !up->pressed);
  CHECK(!button.read_event());
}

TEST_CASE("half an event, or a line that has gone, is an exception and not an event") {
  nk::GpioInput button(23, 5ms, "/dev/null");
  CHECK(::write(kernel_side.get(), "12345678", 8) == 8);
  CHECK_THROWS(button.read_event(), std::runtime_error);
  kernel_side.reset();
  CHECK_THROWS(button.read_event(), std::runtime_error);
  CHECK_THROWS(nk::detail::has_input(1000), std::runtime_error);   // not an open descriptor
}

TEST_CASE("a debounce time that does not fit into 32 bits is refused") {
  CHECK_THROWS(nk::GpioInput(23, -1us, "/dev/null"), std::invalid_argument);
  CHECK_THROWS(nk::GpioInput(23, 4'294'967'296us, "/dev/null"), std::invalid_argument);
}

TEST_CASE("a missing chip or a bad line throws") {
  CHECK_THROWS(nk::GpioOutput(17, "/dev/no-such-chip"), std::system_error);
  CHECK_THROWS(nk::GpioOutput(99, "/dev/null"), std::system_error);
}

TEST_CASE("FakeOutput remembers every set") {
  nk::FakeOutput led("red");
  CHECK(!led.get());
  led.set(true);
  led.set(true);
  led.set(false);
  CHECK(led.history() == (std::vector<bool>{true, true, false}));
}

TEST_CASE("FakeInput behaves like a real button") {
  nk::FakeInput button;
  pollfd waiter{button.fd(), POLLIN, 0};
  CHECK_EQ(::poll(&waiter, 1, 0), 0);
  CHECK(!button.read_event());
  button.press();
  button.press();   // already down: no second edge
  CHECK(button.pressed());
  CHECK_EQ(::poll(&waiter, 1, 0), 1);
  button.release();
  const auto down = button.read_event();
  const auto up = button.read_event();
  CHECK(down && down->pressed);
  CHECK(up && !up->pressed);
  CHECK(up->timestamp_ns >= down->timestamp_ns);
  CHECK(!button.read_event());
}

TEST_CASE("unread events never block FakeInput") {
  nk::FakeInput button;
  for (int i = 0; i < 20'000; ++i) {
    button.press();
    button.release();
  }
  CHECK(button.read_event().has_value());
}

TEST_MAIN()
