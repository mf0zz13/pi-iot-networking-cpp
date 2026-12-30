# Lab walkthrough: nk/gpio.hpp, piece by piece

Keep your own version open beside this text. If your tests pass and your code looks different, compare the reasons and not the letters. Passing tests are strong evidence and no proof, so check your version against the fourteen requirements too. The complete solution is in `m03-gpio/lab/solution/include/nk/gpio.hpp`.

## What was given: the interfaces

```cpp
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
```

Everything after this keeps these promises, twice: once with the kernel behind them, once without. When you are unsure how a function should behave, the comment at the interface decides, and not the class you happen to be writing.

## TODO 1: FakeOutput::set

```cpp
void set(bool on) override {
  // Report changes only. To stderr, so that it does not mix with the program's real output.
  if (verbose_ && on != on_) std::cerr << "[" << name_ << "] " << (on ? "ON" : "off") << "\n";
  on_ = on;
  history_.push_back(on);
}
```

The first line must come before the second. After `on_ = on`, the comparison `on != on_` would always be false, and nothing would ever be printed.

**A wrong version people write:** adding to the history only when the value changes. It looks tidy, and the test answers:

```text
after three set() calls history() has 2 entries. Record every
  call, also one that changes nothing
```

A history that hides repeated calls would hide a real fault: a program that sets the same LED a thousand times a second.

## TODO 2: FakeInput::change

First the given constructor. `pipe2` fills in two numbers, and both get an owner in the next two lines:

```cpp
FakeInput() {
  int ends[2];
  if (::pipe2(ends, O_CLOEXEC | O_NONBLOCK) < 0) throw_errno("pipe2");
  read_end_.reset(ends[0]);
  write_end_.reset(ends[1]);
}
```

Then your part:

```cpp
void change(bool pressed) {
  if (pressed == pressed_) return;   // no change, no edge: a real button cannot do that either
  pressed_ = pressed;
  const auto now = std::chrono::steady_clock::now().time_since_epoch();
  EdgeEvent event{};
  event.pressed = pressed;
  event.timestamp_ns = static_cast<std::uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(now).count());
  // EAGAIN means thousands of events are waiting unread. Drop this one; the kernel's event
  // queue for real pins also has a limit.
  if (::write(write_end_.get(), &event, sizeof event) < 0 && errno != EAGAIN) throw_errno("write");
}
```

- `steady_clock` is the same kind of clock as the kernel's time stamps for real pins. A program that measures how long a press lasted gets sensible numbers from both.
- `pressed_` is set before the event is written. If the event is dropped, `pressed()` still tells the truth. For real pins it is the same: the queue may overflow, and the level is still the level.

There are three ways to treat a failed `write` wrongly, and the tests know each of them:

| Wrong version | What the test says |
|---|---|
| every error throws | `write: Resource temporarily unavailable`, the text for `EAGAIN`, after thousands of presses |
| every error is ignored | `write() failed with 'Bad file descriptor', and nobody was told` |
| `EAGAIN` is tried again in a loop | `press() or release() did not come back: the pipe is full, and nobody reads` |

The last one is the most tempting. "Try again later" is what the name says. But the only one who could make room is the reader, and that is the same program, which is standing in your loop.

## TODO 3: FakeInput::read_event

```cpp
std::optional<EdgeEvent> read_event() override {
  if (!detail::has_input(read_end_.get())) return std::nullopt;
  EdgeEvent event{};
  // A pipe transfers small writes in one piece, so we always get a whole event.
  if (::read(read_end_.get(), &event, sizeof event) != sizeof event) return std::nullopt;
  return event;
}
```

`has_input` was given. It is lesson 6's `poll` with a timeout of 0:

```cpp
inline bool has_input(int fd) {
  pollfd waiter{fd, POLLIN, 0};
  return ::poll(&waiter, 1, 0) > 0;   // timeout 0: only look, do not wait
}
```

Comparing with `sizeof event`, and not with "below 0", also catches a read of too few bytes. With a pipe that can't happen for small writes, and the check costs nothing.

## TODO 4: request_line

```cpp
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
```

This is `blink.cpp`, parts 1 to 3, with parameters. Look at the ownership:

- `chip_fd` owns the chip. It closes at the end of the function, whether we return or throw.
- `request.fd` is a bare number until the last line, where it gets an owner. Nothing can go wrong between `ioctl` and `return`, because nothing stands between them.

**A wrong version people write:** `const int chip_fd = ::open(...)`, with a `::close(chip_fd)` before `return`. The case that works is fine. When the line is busy, `throw_errno` leaves the function, and the chip stays open. The test asks for a busy line and then looks:

```text
the request failed, and the chip's descriptor is still open:
  a UniqueFd would close it
```

A device that retries every second would run out of descriptors in about 17 minutes: module 02 showed you the limit of 1024.

**Another one:** leaving out the `{}` behind `request`. Our pretend kernel checks the spare fields, as the real one does, and adds a note:

```text
  note  the request is refused: a spare field is not zero. Is there
        a {} behind the form?
```

In our run, two of the thirteen tests failed that way, and the others passed, because the memory happened to be zero there. That is what makes this mistake nasty. Make the braces a habit.

About the texts. `request GPIO23 on /dev/gpiochip0: Device or resource busy` tells you which pin, which chip, and why. In six months you will read such a line in a log, and be glad of all three. Both texts are made before their system call, for the reason you know from module 02: `throw_errno` reads `errno`, and nothing should come in between. If you wrote `throw_errno("open " + chip)`, the tests pass, and it will nearly always work.

## TODO 5: read_line

```cpp
inline bool read_line(int line_fd) {
  gpio_v2_line_values values{};
  values.mask = 1;   // bit 0 = the first (and only) line of our request
  if (::ioctl(line_fd, GPIO_V2_LINE_GET_VALUES_IOCTL, &values) < 0) throw_errno("read GPIO line");
  return (values.bits & 1) != 0;
}
```

`mask` goes in, `bits` comes out. Both classes use this function: for an output it returns what you have set, for an input what the button does.

**A wrong version:** forgetting the mask. The test says `values.mask must be 1: which line do you ask about?`. The real kernel would answer with `EINVAL`.

## TODO 6: GpioOutput

```cpp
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
```

The class has one member and no destructor of its own. `UniqueFd` closes the line. The class can also be moved, and not copied, which is right: one LED, one owner. You got all of this from module 02 without writing it again.

`set` does not remember the value in a `bool`, and `get` asks the kernel. That is slower than a member variable, but there is only one truth, and it is where the pin is.

Why doesn't the destructor switch the LED off? It would have to call `ioctl`, and that can fail. A destructor must not throw, so the failure would go unnoticed. And some programs want the last state to stay visible. So the class only gives the line back, and the comment says what is left to you.

## TODO 7: the GpioInput constructor

```cpp
// Button contacts bounce: one press is a burst of on/off for a few milliseconds. The kernel
// reports a change only after the level has been stable for the `debounce` time.
explicit GpioInput(unsigned line, std::chrono::microseconds debounce = std::chrono::milliseconds(5),
                   const std::string& chip = "/dev/gpiochip0") {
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
```

Here is what each missing piece would do on the bench. In the tests, each has its own message:

| Forgotten | What you would see on the board |
|---|---|
| `BIAS_PULL_UP` | a button that looks pressed all the time, or presses that nobody made |
| `ACTIVE_LOW` | the LED lights when you let go |
| `EDGE_RISING` | releases only, no presses |
| `EDGE_FALLING` | presses only: `bench_check` never prints how long |
| `num_attrs = 1` | the debounce time is ignored: now and then one press counts twice |

The last one is the hardest to find. The code reads as if debouncing were on, and it works most of the time. The kernel only looks at as many attributes as `num_attrs` says.

The parameter is `std::chrono::microseconds`, but the default is `milliseconds(5)`, and callers may write `5ms`. The conversion from a coarse unit to a finer one is automatic, as you know from module 02. Nobody can mix up the units.

## TODO 8: GpioInput::read_event

```cpp
std::optional<EdgeEvent> read_event() override {
  // Look first: read() on this descriptor would block until the next press.
  if (!detail::has_input(line_.get())) return std::nullopt;
  gpio_v2_line_event event{};
  while (::read(line_.get(), &event, sizeof event) < 0) {
    if (errno != EINTR) throw_errno("read GPIO event");
  }
  return EdgeEvent{event.id == GPIO_V2_LINE_EVENT_RISING_EDGE, event.timestamp_ns};
}
```

**A wrong version people write:** `read` without looking first. On the board it seems to work, because you press the button. But the function's promise is "never blocks". In the tests nobody presses. After five seconds, the test program gives up on your function and prints `read_event() did not come back`.

**Another one:** `if (::read(...) < 0) return std::nullopt;`. It looks careful. But `nullopt` means "nothing waits", and here something did wait. The test lets `read` answer `EINTR` twice while an event is in the queue, and says `the waiting event was lost: call read() again`. In this course, real interruptions come with signals, in module 14.

`event.id == GPIO_V2_LINE_EVENT_RISING_EDGE` turns the kernel's word into ours. From here on, nobody in the program needs to know about edges, levels or pull-ups. They see `pressed`.

The two remaining functions are one line each, and were given:

```cpp
bool pressed() override { return detail::read_line(line_.get()); }
int fd() const override { return line_.get(); }
```

`fd()` lends the descriptor out and keeps the ownership. Whoever gets it may `poll` it, and must not close it.

## How the tests could check this without a pin

There are two different tricks in this module, and it is worth telling them apart.

**Fakes** replace our own interface. A program that takes an `InputPin&` can be tested with a `FakeInput`. That is the trick for everyone who *uses* the header.

But who tests `GpioInput` itself? It *is* the part that talks to the kernel. So the test program defines its own functions named `ioctl` and `read`. The linker finds those first, and your code calls them without knowing. The pretend `ioctl` looks at your request and answers with a pipe in place of a line. You met the same trick in the tests of module 02, with `close`.

Neither can prove that the wires are right. That is what `lab_bench_check` and your eyes are for.

## Where this header goes next

- **Module 04** shows a number on the three LEDs, one bit each.
- **Module 05** adds the sensor, and a function `open_bench()` that returns all parts at once, real or simulated. It uses the same idea as `open_led` in the tutorial.
- **Module 08** lets another computer switch your LEDs over the network. The server only knows `OutputPin`.
- **Module 13** waits for the button and for many network conversations at the same time. That works because `InputPin` has `fd()`: for the kernel, a finger and a network message are both "a descriptor with something to read".
- **Module 20** gives red, yellow and green their final meaning: fault, connecting, online.

The header does not change again. Whenever a later program lights an LED, it runs the lines you wrote today.
