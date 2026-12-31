// M03 — LEDs and buttons through /dev/gpiochip0 (linux/gpio.h, version 2 of the interface).
#pragma once
#include <fcntl.h>
#include <linux/gpio.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <chrono>
#include <cstdint>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

namespace nk {

// The rest of a program uses only these two interfaces. That lets it run with real pins on
// the Pi and with fake pins in a test, without changing a line.
struct OutputPin {
  virtual ~OutputPin() = default;
  virtual void set(bool on) = 0;
  virtual bool get() const = 0;
};

struct EdgeEvent {
  bool pressed;                 // true = pushed down, false = let go
  std::uint64_t timestamp_ns;   // monotonic clock: good for measuring how long a press lasted
};

struct InputPin {
  virtual ~InputPin() = default;
  virtual bool pressed() = 0;                          // the state right now
  virtual int fd() const = 0;                          // poll() reports POLLIN when an event waits
  virtual std::optional<EdgeEvent> read_event() = 0;   // never blocks; nullopt = nothing waiting
};

namespace detail {

// Asks the kernel for one GPIO line. We get a new descriptor that stands for this line only,
// and the line stays ours (nobody else can use it) until that descriptor is closed.
inline UniqueFd request_line(const std::string& chip, unsigned line, const gpio_v2_line_config& config) {
  const std::string open_text = "open " + chip;   // before the call: making a text may change errno
  const UniqueFd chip_fd(::open(chip.c_str(), O_RDWR | O_CLOEXEC));
  if (!chip_fd) throw_errno(open_text);

  gpio_v2_line_request request{};   // {} sets every field to zero; the kernel insists on that
  request.offsets[0] = line;
  request.num_lines = 1;
  request.config = config;
  constexpr std::string_view name = "netkit";   // `gpioinfo` shows this as the line's user
  name.copy(request.consumer, sizeof request.consumer - 1);
  const std::string request_text = "request GPIO" + std::to_string(line) + " on " + chip;
  if (::ioctl(chip_fd.get(), GPIO_V2_GET_LINE_IOCTL, &request) < 0) throw_errno(request_text);
  return UniqueFd(request.fd);
}

inline bool read_line(int line_fd) {
  gpio_v2_line_values values{};
  values.mask = 1;   // bit 0 = the first (and only) line of our request
  if (::ioctl(line_fd, GPIO_V2_LINE_GET_VALUES_IOCTL, &values) < 0) throw_errno("read GPIO line");
  return (values.bits & 1) != 0;
}

// Can something be read right now? This only looks, and never waits.
inline bool has_input(int fd) {
  pollfd waiter{fd, POLLIN, 0};
  while (::poll(&waiter, 1, 0) < 0) {   // timeout 0: only look
    if (errno != EINTR) throw_errno("poll");
  }
  if ((waiter.revents & POLLIN) != 0) return true;
  // Any other news is bad news: the other end is gone, or this is no open descriptor.
  if (waiter.revents != 0) throw std::runtime_error("poll: nothing can be read here any more");
  return false;
}

}  // namespace detail

// An LED. It starts switched off. Switch it off yourself before the program ends: what a pin
// does after its descriptor is closed depends on the kernel version.
class GpioOutput : public OutputPin {
 public:
  explicit GpioOutput(unsigned line, const std::string& chip = "/dev/gpiochip0") {
    gpio_v2_line_config config{};
    config.flags = GPIO_V2_LINE_FLAG_OUTPUT;
    line_ = detail::request_line(chip, line, config);
  }

  void set(bool on) override {
    gpio_v2_line_values values{};
    values.mask = 1;
    values.bits = on ? 1 : 0;
    if (::ioctl(line_.get(), GPIO_V2_LINE_SET_VALUES_IOCTL, &values) < 0) throw_errno("set GPIO line");
  }

  bool get() const override { return detail::read_line(line_.get()); }

 private:
  UniqueFd line_;
};

// A button between the pin and GND. The pull-up resistor inside the Pi holds the pin at 3.3 V
// while the button is open, and pressing it pulls the pin to 0 V. So "pressed" is the LOW
// level. The ACTIVE_LOW flag makes the kernel turn that round, and from then on
// "active" and "rising edge" both mean "pressed".
class GpioInput : public InputPin {
 public:
  // Button contacts bounce: one press is a burst of on/off for a few milliseconds. The kernel
  // reports a change only after the level has been stable for the `debounce` time.
  explicit GpioInput(unsigned line, std::chrono::microseconds debounce = std::chrono::milliseconds(5),
                     const std::string& chip = "/dev/gpiochip0") {
    // The kernel's field has 32 bits. A cast alone would turn -1 into 71 minutes.
    // std::in_range<T>(n), from <utility>, asks: does the number n fit into the type T?
    if (!std::in_range<std::uint32_t>(debounce.count())) {
      throw std::invalid_argument("debounce time out of range: " + std::to_string(debounce.count()) + " us");
    }
    gpio_v2_line_config config{};
    config.flags = GPIO_V2_LINE_FLAG_INPUT | GPIO_V2_LINE_FLAG_BIAS_PULL_UP |
                   GPIO_V2_LINE_FLAG_ACTIVE_LOW | GPIO_V2_LINE_FLAG_EDGE_RISING |
                   GPIO_V2_LINE_FLAG_EDGE_FALLING;
    config.num_attrs = 1;
    config.attrs[0].mask = 1;   // applies to line 0 of the request
    config.attrs[0].attr.id = GPIO_V2_LINE_ATTR_ID_DEBOUNCE;
    config.attrs[0].attr.debounce_period_us = static_cast<std::uint32_t>(debounce.count());
    line_ = detail::request_line(chip, line, config);
  }

  bool pressed() override { return detail::read_line(line_.get()); }
  int fd() const override { return line_.get(); }

  std::optional<EdgeEvent> read_event() override {
    // Look first: read() on this descriptor would block until the next press.
    if (!detail::has_input(line_.get())) return std::nullopt;
    gpio_v2_line_event event{};
    ssize_t got = ::read(line_.get(), &event, sizeof event);
    while (got < 0 && errno == EINTR) got = ::read(line_.get(), &event, sizeof event);
    if (got < 0) throw_errno("read GPIO event");
    if (got != sizeof event) throw std::runtime_error("read GPIO event: not a whole event");
    return EdgeEvent{event.id == GPIO_V2_LINE_EVENT_RISING_EDGE, event.timestamp_ns};
  }

 private:
  UniqueFd line_;
};

// An LED without hardware. It remembers every set(), so a test can check what a program did.
class FakeOutput : public OutputPin {
 public:
  explicit FakeOutput(std::string name = "", bool verbose = false)
      : name_(std::move(name)), verbose_(verbose) {}

  void set(bool on) override {
    // Report changes only. To stderr, so that it does not mix with the program's real output.
    if (verbose_ && on != on_) std::cerr << "[" << name_ << "] " << (on ? "ON" : "off") << "\n";
    on_ = on;
    history_.push_back(on);
  }
  bool get() const override { return on_; }

  const std::vector<bool>& history() const { return history_; }

 private:
  std::string name_;
  bool verbose_;
  bool on_ = false;
  std::vector<bool> history_;
};

// A button without hardware. press() and release() put events into a pipe. The reading end of
// a pipe works with poll(), exactly like the descriptor of a real GPIO line.
class FakeInput : public InputPin {
 public:
  FakeInput() {
    int ends[2];
    if (::pipe2(ends, O_CLOEXEC | O_NONBLOCK) < 0) throw_errno("pipe2");
    read_end_.reset(ends[0]);
    write_end_.reset(ends[1]);
  }

  void press() { change(true); }
  void release() { change(false); }

  bool pressed() override { return pressed_; }
  int fd() const override { return read_end_.get(); }

  std::optional<EdgeEvent> read_event() override {
    if (!detail::has_input(read_end_.get())) return std::nullopt;
    EdgeEvent event{};
    ssize_t got = ::read(read_end_.get(), &event, sizeof event);
    while (got < 0 && errno == EINTR) got = ::read(read_end_.get(), &event, sizeof event);
    if (got < 0) throw_errno("read");
    // One writer, one reader, and both use whole events. Anything else is a bug: say so.
    if (got != sizeof event) throw std::runtime_error("read: not a whole event");
    return event;
  }

 private:
  void change(bool pressed) {
    if (pressed == pressed_) return;   // no change, no edge: a real button cannot do that either
    pressed_ = pressed;
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    EdgeEvent event{};
    event.pressed = pressed;
    event.timestamp_ns = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(now).count());
    // EAGAIN: the pipe is full of events that nobody has read. Drop this one; the kernel's
    // event queue for real pins also has a limit.
    if (::write(write_end_.get(), &event, sizeof event) < 0 && errno != EAGAIN) throw_errno("write");
  }

  UniqueFd read_end_;
  UniqueFd write_end_;
  bool pressed_ = false;
};

}  // namespace nk
