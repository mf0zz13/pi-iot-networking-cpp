// Tests for nk/gpio.hpp, TODO 1 to 8. No hardware is needed.
//
// This program brings its own ioctl(), which wins over the one in the C library. So the test can
// play the kernel: it checks what your code asks for, and a pipe takes the place of the GPIO line.
#include "nk/gpio.hpp"

#include <signal.h>

#include <algorithm>
#include <cstdarg>
#include <sstream>
#include <vector>

#include "nktest.hpp"

using namespace std::chrono_literals;

static void expect(bool ok, const std::string& message) {
  if (!ok) throw nktest::Failure{message};
}

// ---- the pretend kernel ----
static gpio_v2_line_request last_request;
static int chip_fd = -1;        // the descriptor that the line was requested through
static nk::UniqueFd line_side;  // the kernel's end of the line
static bool level = false;
static int set_calls = 0;
static bool mask_was_set = true;
static bool values_fail = false;

extern "C" int ioctl(int fd, unsigned long command, ...) noexcept {
  va_list args;
  va_start(args, command);
  void* argument = va_arg(args, void*);
  va_end(args);
  if (command == GPIO_V2_GET_LINE_IOCTL) {
    auto* request = static_cast<gpio_v2_line_request*>(argument);
    chip_fd = fd;
    const auto is_zero = [](__u32 n) { return n == 0; };
    const bool clean = std::all_of(std::begin(request->padding), std::end(request->padding), is_zero) &&
                       std::all_of(std::begin(request->config.padding), std::end(request->config.padding), is_zero);
    if (request->offsets[0] == 98) {
      errno = EBUSY;  // somebody else holds this line
      return -1;
    }
    if (request->offsets[0] >= 58 || request->num_lines != 1 || !clean) {
      errno = EINVAL;
      return -1;
    }
    int ends[2];
    if (::pipe(ends) < 0) return -1;
    request->fd = ends[0];
    line_side.reset(ends[1]);
    last_request = *request;
    return 0;
  }
  if (values_fail) {
    errno = EIO;
    return -1;
  }
  auto* values = static_cast<gpio_v2_line_values*>(argument);
  if (command == GPIO_V2_LINE_SET_VALUES_IOCTL) {
    ++set_calls;
    mask_was_set = (values->mask == 1);
    if (mask_was_set) level = (values->bits & 1) != 0;
  } else if (command == GPIO_V2_LINE_GET_VALUES_IOCTL) {
    mask_was_set = (values->mask == 1);
    values->bits = (mask_was_set && level) ? 1 : 0;
  }
  return 0;
}

static bool is_open(int fd) { return ::fcntl(fd, F_GETFD) != -1; }

static bool poll_sees_input(int fd) {
  pollfd waiter{fd, POLLIN, 0};
  return ::poll(&waiter, 1, 0) == 1;
}

static void send_edge(__u32 id, std::uint64_t timestamp_ns) {
  gpio_v2_line_event event{};
  event.id = id;
  event.timestamp_ns = timestamp_ns;
  expect(::write(line_side.get(), &event, sizeof event) == sizeof event, "the test could not send an event");
}

// A read_event() that waits would hang the test. After 5 seconds, say so and stop.
static void stuck(int) {
  constexpr std::string_view text =
      "\n  FAIL  read_event() did not come back: read() waits until there is an event.\n"
      "        Look with detail::has_input() first, and return nullopt when nothing waits.\n";
  if (::write(STDOUT_FILENO, text.data(), text.size()) < 0) ::_exit(2);
  ::_exit(1);
}

struct Capture {  // collects what is printed to std::cerr
  std::ostringstream text;
  std::streambuf* old = std::cerr.rdbuf(text.rdbuf());
  ~Capture() { std::cerr.rdbuf(old); }
};

// ---- the fakes ----
TEST_CASE("TODO 1: FakeOutput remembers the state and every set()") {
  nk::FakeOutput led("red");
  expect(!led.get(), "a new FakeOutput must be off");
  led.set(true);
  expect(led.get(), "get() must be true after set(true)");
  led.set(true);
  led.set(false);
  expect(!led.get(), "get() must be false after set(false)");
  expect(led.history().size() == 3,
         "after three set() calls history() has " + std::to_string(led.history().size()) +
             " entries. Record every call, also one that changes nothing");
  expect(led.history() == (std::vector<bool>{true, true, false}), "history() must hold on, on, off in that order");
}

TEST_CASE("TODO 1: a verbose FakeOutput prints changes only") {
  Capture capture;
  nk::FakeOutput quiet("red");
  quiet.set(true);
  expect(capture.text.str().empty(), "a FakeOutput that is not verbose must print nothing");
  nk::FakeOutput led("green", true);
  led.set(false);  // it is off already
  led.set(true);
  led.set(true);
  led.set(false);
  CHECK_EQ(capture.text.str(), "[green] ON\n[green] off\n");
}

TEST_CASE("TODO 2: press() and release() change the state and wake poll()") {
  nk::FakeInput button;
  expect(!button.pressed(), "a new FakeInput must not be pressed");
  expect(!poll_sees_input(button.fd()), "nothing happened yet, but poll() reports an event");
  button.press();
  expect(button.pressed(), "pressed() must be true after press()");
  expect(poll_sees_input(button.fd()), "after press(), poll() on fd() must report POLLIN. Was the event written?");
  button.release();
  expect(!button.pressed(), "pressed() must be false after release()");
}

TEST_CASE("TODO 2: thousands of unread events do no harm") {
  ::alarm(5);
  nk::FakeInput button;
  for (int i = 0; i < 20'000; ++i) {
    button.press();
    button.release();
  }
  ::alarm(0);
  expect(!button.pressed(), "the state must stay right, even if events are dropped");
}

TEST_CASE("TODO 3: FakeInput gives each edge back once, in order") {
  nk::FakeInput button;
  button.release();  // it is up already: no edge
  expect(!button.read_event(), "release() on a button that is up must not make an event");
  button.press();
  button.press();  // it is down already: no edge
  button.release();
  const auto down = button.read_event();
  expect(down.has_value(), "press() happened, but read_event() returned nullopt");
  expect(down->pressed, "the first event must be the press");
  const auto up = button.read_event();
  expect(up.has_value(), "release() happened, but there was no second event");
  expect(!up->pressed, "the second event must be the release. Pressing twice makes one edge only");
  expect(down->timestamp_ns > 0 && up->timestamp_ns >= down->timestamp_ns, "timestamps must not run backwards");
  expect(!button.read_event(), "both events were read, so read_event() must return nullopt now");
}

// ---- the real pins, with the pretend kernel ----
TEST_CASE("TODO 4: request_line asks for one line and gives its descriptor back") {
  gpio_v2_line_config config{};
  config.flags = GPIO_V2_LINE_FLAG_OUTPUT;
  int number = -1;
  {
    const nk::UniqueFd line = nk::detail::request_line("/dev/null", 17, config);
    number = line.get();
    CHECK_EQ(number, last_request.fd);
    CHECK_EQ(last_request.offsets[0], 17u);
    expect(last_request.config.flags == config.flags, "request.config must be the config that was passed in");
    CHECK_EQ(std::string(last_request.consumer), "netkit");
    expect(!is_open(chip_fd), "the chip's descriptor is still open: give it to a UniqueFd");
    expect(is_open(number), "the line's descriptor was closed too early");
  }
  expect(!is_open(number), "the line's descriptor must be closed when its UniqueFd ends");
}

TEST_CASE("TODO 4: a failed request says why") {
  const gpio_v2_line_config config{};
  try {
    nk::detail::request_line("/dev/no-such-chip", 17, config);
    expect(false, "a chip that does not exist must throw");
  } catch (const std::system_error& e) {
    expect(e.code().value() == ENOENT, std::string("expected 'No such file or directory', got: ") + e.what());
    expect(std::string(e.what()).find("/dev/no-such-chip") != std::string::npos,
           std::string("the message must name the chip, but it is: ") + e.what());
  }
  try {
    nk::detail::request_line("/dev/null", 98, config);
    expect(false, "a line that is in use must throw");
  } catch (const std::system_error& e) {
    expect(e.code().value() == EBUSY, std::string("expected 'Device or resource busy', got: ") + e.what());
    expect(std::string(e.what()).find("98") != std::string::npos,
           std::string("the message must name the line number, but it is: ") + e.what());
    expect(!is_open(chip_fd), "the request failed, and the chip's descriptor is still open: a UniqueFd would close it");
  }
}

TEST_CASE("TODO 5: read_line reads the first line of the request") {
  level = true;
  expect(nk::detail::read_line(0), mask_was_set ? "the line is active, but read_line() returned false"
                                                : "values.mask must be 1: which line do you ask about?");
  level = false;
  expect(!nk::detail::read_line(0), "the line is inactive, but read_line() returned true");
  values_fail = true;
  bool threw = false;
  try {
    nk::detail::read_line(0);
  } catch (const std::system_error&) {
    threw = true;
  }
  values_fail = false;
  expect(threw, "when the ioctl fails, read_line() must throw a std::system_error");
}

TEST_CASE("TODO 6: GpioOutput asks for an output and drives it") {
  level = false;
  set_calls = 0;
  nk::GpioOutput led(17, "/dev/null");
  CHECK_EQ(last_request.offsets[0], 17u);
  expect(last_request.config.flags == GPIO_V2_LINE_FLAG_OUTPUT, "GpioOutput needs GPIO_V2_LINE_FLAG_OUTPUT and nothing else");
  led.set(true);
  expect(set_calls == 1, "set() must make one GPIO_V2_LINE_SET_VALUES_IOCTL call");
  expect(mask_was_set, "values.mask must be 1: which line do you want to change?");
  expect(level, "set(true) must send bits = 1");
  expect(led.get(), "get() must be true after set(true)");
  led.set(false);
  expect(!level, "set(false) must send bits = 0");
  values_fail = true;
  bool threw = false;
  try {
    led.set(true);
  } catch (const std::system_error&) {
    threw = true;
  }
  values_fail = false;
  expect(threw, "when the ioctl fails, set() must throw a std::system_error");
}

TEST_CASE("TODO 7: GpioInput asks for pull-up, active-low, both edges and debounce") {
  nk::GpioInput button(23, 7ms, "/dev/null");
  CHECK_EQ(last_request.offsets[0], 23u);
  const auto flags = last_request.config.flags;
  const auto has = [&](__u64 flag) { return (flags & flag) != 0; };
  expect(has(GPIO_V2_LINE_FLAG_INPUT), "GPIO_V2_LINE_FLAG_INPUT is missing");
  expect(!has(GPIO_V2_LINE_FLAG_OUTPUT), "a button pin must never be an output");
  expect(has(GPIO_V2_LINE_FLAG_BIAS_PULL_UP), "the pull-up is missing: nothing would hold the pin high while the button is open");
  expect(has(GPIO_V2_LINE_FLAG_ACTIVE_LOW), "ACTIVE_LOW is missing: pressed and released would be swapped");
  expect(has(GPIO_V2_LINE_FLAG_EDGE_RISING), "EDGE_RISING is missing: presses would make no event");
  expect(has(GPIO_V2_LINE_FLAG_EDGE_FALLING), "EDGE_FALLING is missing: releases would make no event");
  expect(last_request.config.num_attrs == 1, "num_attrs must be 1, or the kernel ignores the debounce time");
  const auto& attribute = last_request.config.attrs[0];
  expect(attribute.mask == 1, "attrs[0].mask must be 1: which line is the debounce time for?");
  expect(attribute.attr.id == GPIO_V2_LINE_ATTR_ID_DEBOUNCE, "attrs[0].attr.id must be the DEBOUNCE id");
  CHECK_EQ(attribute.attr.debounce_period_us, 7000u);
  level = true;
  expect(button.pressed(), "the line is active, but pressed() is false");
  level = false;
}

TEST_CASE("TODO 8: GpioInput gives each edge back once and never waits") {
  nk::GpioInput button(23, 5ms, "/dev/null");
  ::alarm(5);
  expect(!button.read_event(), "nothing happened, but read_event() returned an event");
  send_edge(GPIO_V2_LINE_EVENT_RISING_EDGE, 123);
  send_edge(GPIO_V2_LINE_EVENT_FALLING_EDGE, 456);
  const auto down = button.read_event();
  expect(down.has_value(), "an event was waiting, but read_event() returned nullopt");
  expect(down->pressed, "a rising edge means pressed");
  CHECK_EQ(down->timestamp_ns, std::uint64_t{123});
  const auto up = button.read_event();
  expect(up.has_value(), "a second event was waiting, but read_event() returned nullopt");
  expect(!up->pressed, "a falling edge means released");
  CHECK_EQ(up->timestamp_ns, std::uint64_t{456});
  expect(!button.read_event(), "both events were read, so read_event() must return nullopt now");
  ::alarm(0);
}

int main() {
  ::signal(SIGALRM, stuck);
  return nktest::run_all();
}
