// M03 — LEDs and buttons through /dev/gpiochip0 (linux/gpio.h, version 2 of the interface).
//
// Eight functions are missing. The TODO numbers give the order to work in: first the fake
// parts, which need no hardware, then the real pins.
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
  // TODO 4: open the chip, fill in a gpio_v2_line_request, and ask with ioctl.
  //         - one line, with the settings from `config`
  //         - the consumer name is "netkit"; `gpioinfo` shows it as the line's user
  //         - if open or ioctl fails, call throw_errno. Its text names the chip, and for a
  //           failed request the line too. Make each text before the call it is for (module 02)
  //         - return the descriptor of the line; the chip's own descriptor must not leak
  (void)chip;    // delete these three lines
  (void)line;
  (void)config;
  throw std::logic_error("TODO 4: request_line is not written yet");
}

inline bool read_line(int line_fd) {
  // TODO 5: ask for the value of the first (and only) line of our request.
  //         Set `mask` before the call, look at the lowest bit of `bits` after it.
  (void)line_fd;   // delete this line
  throw std::logic_error("TODO 5: read_line is not written yet");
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
    // TODO 6a: a config with the right flag, then detail::request_line. Keep the result in line_.
    (void)line;   // delete these two lines
    (void)chip;
    throw std::logic_error("TODO 6a: the GpioOutput constructor is not written yet");
  }

  void set(bool on) override {
    // TODO 6b: tell the kernel the new value. A failed ioctl becomes an exception.
    (void)on;   // delete this line
    throw std::logic_error("TODO 6b: GpioOutput::set is not written yet");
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
    // TODO 7: five flags and one attribute (the debounce time), then detail::request_line.
    //         `debounce` is in microseconds already, and so is the kernel's field. The check above
    //         has made sure that it fits.
    (void)line;   // delete these two lines
    (void)chip;
    throw std::logic_error("TODO 7: the GpioInput constructor is not written yet");
  }

  bool pressed() override { return detail::read_line(line_.get()); }
  int fd() const override { return line_.get(); }

  std::optional<EdgeEvent> read_event() override {
    // TODO 8: nothing waiting? Return nullopt, without calling read().
    //         Otherwise read one gpio_v2_line_event, with the same care as in TODO 3, and
    //         translate it into an EdgeEvent.
    throw std::logic_error("TODO 8: GpioInput::read_event is not written yet");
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
    // TODO 1: if verbose_ is set and the value changes, print "[name] ON" or "[name] off" and a
    //         newline to std::cerr. Then remember the value in on_ and in history_, every time.
    (void)on;   // delete this line
    throw std::logic_error("TODO 1: FakeOutput::set is not written yet");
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
    // O_NONBLOCK: when the pipe is full, write() fails with EAGAIN instead of waiting.
    if (::pipe2(ends, O_CLOEXEC | O_NONBLOCK) < 0) throw_errno("pipe2");
    read_end_.reset(ends[0]);
    write_end_.reset(ends[1]);
  }

  void press() { change(true); }
  void release() { change(false); }

  bool pressed() override { return pressed_; }
  int fd() const override { return read_end_.get(); }

  std::optional<EdgeEvent> read_event() override {
    // TODO 3: nothing waiting? Return nullopt. Otherwise read one EdgeEvent from the pipe.
    //         If read() fails with EINTR, try again; any other error becomes an exception.
    //         So does a read() that brings less than a whole event.
    throw std::logic_error("TODO 3: FakeInput::read_event is not written yet");
  }

 private:
  void change(bool pressed) {
    // TODO 2a: no change, no edge. If the button is in this state already, return.
    //          Otherwise remember the new state in pressed_.
    (void)pressed;   // delete these two lines
    throw std::logic_error("TODO 2: FakeInput::change is not written yet");

    // Given: the event, with the time from the monotonic clock.
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    EdgeEvent event{};
    event.pressed = pressed;
    event.timestamp_ns = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(now).count());
    // TODO 2b: write the event into the pipe. If write() fails with EAGAIN, the pipe is full of
    //          unread events: drop this one, because the kernel's queue for real pins also has a
    //          limit. Any other error becomes an exception.
    (void)event;   // delete this line
  }

  UniqueFd read_end_;
  UniqueFd write_end_;
  bool pressed_ = false;
};

}  // namespace nk
