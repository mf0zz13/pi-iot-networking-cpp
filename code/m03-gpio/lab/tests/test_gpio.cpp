// Tests for nk/gpio.hpp, TODO 1 to 8. No hardware is needed.
//
// This program brings its own ioctl(), read() and poll(), which win over those in the C library. So
// the test can play the kernel: it checks what your code asks for and whom it asks, a pipe takes the
// place of each GPIO line, and read() and poll() can claim that they were interrupted.
#include "nk/gpio.hpp"

#include <signal.h>
#include <sys/stat.h>
#include <sys/syscall.h>

#include <algorithm>
#include <cstdarg>
#include <ctime>
#include <memory>
#include <sstream>
#include <vector>

#include "nktest.hpp"

using namespace std::chrono_literals;

static void expect(bool ok, const std::string& message) {
  if (!ok) throw nktest::Failure{message};
}

// ---- the pretend kernel ----
struct Line {
  int fd;                   // the number that your code got
  ino_t pipe;               // which pipe that is: a number can be given out again
  unsigned gpio;
  bool output;
  nk::UniqueFd kernel_end;  // the test writes the events here
  bool active = false;
};
static std::vector<Line> lines;
static gpio_v2_line_request last_request;
static int requests = 0;
static int chip_fd = -1;  // the descriptor that the line was requested through
static int set_calls = 0;
static bool mask_was_set = true;
static bool values_fail = false;
static int interrupted_reads = 0;  // so many calls of read() answer EINTR
static int interrupted_polls = 0;  // and so many calls of poll()

static bool is_open(int fd) { return ::fcntl(fd, F_GETFD) != -1; }

static ino_t inode_of(int fd) {
  struct stat found{};
  return ::fstat(fd, &found) == 0 ? found.st_ino : 0;
}

// Makes a line and returns its descriptor, or -1.
static int new_line(unsigned gpio, bool output) {
  int ends[2];
  if (::pipe(ends) < 0) return -1;
  lines.push_back(Line{ends[0], inode_of(ends[0]), gpio, output, nk::UniqueFd(ends[1])});
  return ends[0];
}

static Line* line_behind(int fd) {
  for (Line& line : lines) {
    if (line.fd == fd && line.pipe == inode_of(fd)) return &line;
  }
  return nullptr;
}

// The line that was requested last for this GPIO number.
static Line& line_for(unsigned gpio) {
  for (auto line = lines.rbegin(); line != lines.rend(); ++line) {
    if (line->gpio == gpio) return *line;
  }
  throw nktest::Failure{"nobody asked the chip for GPIO" + std::to_string(gpio)};
}

extern "C" ssize_t read(int fd, void* buffer, size_t size) {
  if (interrupted_reads > 0) {
    --interrupted_reads;
    errno = EINTR;
    return -1;
  }
  return static_cast<ssize_t>(::syscall(SYS_read, fd, buffer, size));
}

extern "C" int poll(pollfd* fds, nfds_t count, int timeout_ms) {
  if (interrupted_polls > 0) {
    --interrupted_polls;
    errno = EINTR;
    return -1;
  }
  timespec time{timeout_ms / 1000, (timeout_ms % 1000) * 1'000'000L};
  return static_cast<int>(::syscall(SYS_ppoll, fds, count, timeout_ms < 0 ? nullptr : &time, nullptr, 0));
}

static int refuse(int error, const std::string& why) {  // the real kernel gives the number only. We say why
  std::cout << "  note  " << why << "\n";
  errno = error;
  return -1;
}

extern "C" int ioctl(int fd, unsigned long command, ...) noexcept {
  va_list args;
  va_start(args, command);
  void* argument = va_arg(args, void*);
  va_end(args);
  if (command == GPIO_V2_GET_LINE_IOCTL) {
    auto* request = static_cast<gpio_v2_line_request*>(argument);
    ++requests;
    chip_fd = fd;
    if (!is_open(fd)) return refuse(EBADF, "the request went to a descriptor that is not open. Ask the chip");
    const auto is_zero = [](__u32 n) { return n == 0; };
    const bool clean = std::all_of(std::begin(request->padding), std::end(request->padding), is_zero) &&
                       std::all_of(std::begin(request->config.padding), std::end(request->config.padding), is_zero);
    if (request->offsets[0] == 98) {
      errno = EBUSY;  // somebody else holds this line
      return -1;
    }
    if (request->num_lines != 1) return refuse(EINVAL, "the request is refused: num_lines must be 1");
    if (!clean) {
      return refuse(EINVAL, "the request is refused: a spare field is not zero. Is there a {} behind the form?");
    }
    request->fd = new_line(request->offsets[0], (request->config.flags & GPIO_V2_LINE_FLAG_OUTPUT) != 0);
    last_request = *request;
    return request->fd < 0 ? -1 : 0;
  }
  if (command != GPIO_V2_LINE_SET_VALUES_IOCTL && command != GPIO_V2_LINE_GET_VALUES_IOCTL) {
    return refuse(ENOTTY, "an ioctl() with a command that this lab does not need. Compare it with the table in lesson 4");
  }
  Line* line = line_behind(fd);
  if (line == nullptr) {
    return refuse(EBADF, "an ioctl() went to a descriptor that is no line. Ask the one that request_line returned");
  }
  if (values_fail) {
    errno = EIO;
    return -1;
  }
  auto* values = static_cast<gpio_v2_line_values*>(argument);
  mask_was_set = (values->mask == 1);
  if (command == GPIO_V2_LINE_SET_VALUES_IOCTL) {
    if (!line->output) return refuse(EPERM, "SET_VALUES on a line that was not requested as an output");
    ++set_calls;
    if (mask_was_set) line->active = (values->bits & 1) != 0;
  } else {
    values->bits = (mask_was_set && line->active) ? 1 : 0;
  }
  return 0;
}

static bool poll_sees_input(int fd) {
  pollfd waiter{fd, POLLIN, 0};
  return ::poll(&waiter, 1, 0) == 1;
}

static void send_edge(__u32 id, std::uint64_t timestamp_ns) {
  gpio_v2_line_event event{};
  event.id = id;
  event.timestamp_ns = timestamp_ns;
  expect(::write(line_for(23).kernel_end.get(), &event, sizeof event) == sizeof event, "the test could not send an event");
}

// A function that waits for ever would hang the test. After 5 seconds, say so and stop.
static std::string_view stuck_text;
static void stuck(int) {
  if (::write(STDOUT_FILENO, stuck_text.data(), stuck_text.size()) < 0) ::_exit(2);
  ::_exit(1);
}
constexpr std::string_view stuck_reading =
    "  FAIL  read_event() did not come back: read() waits until there is an event.\n"
    "        Look with detail::has_input() first, and return nullopt when nothing waits.\n";
constexpr std::string_view stuck_writing =
    "  FAIL  press() or release() did not come back: the pipe is full, and nobody reads.\n"
    "        When write() fails with EAGAIN, drop the event. Do not try again.\n";

constexpr std::string_view stuck_repeating =
    "  FAIL  read_event() did not come back after a failed read().\n"
    "        Repeat it only when errno is EINTR. Any other error becomes an exception.\n";

struct TimeLimit {
  explicit TimeLimit(std::string_view text) {
    stuck_text = text;
    ::alarm(5);
  }
  ~TimeLimit() { ::alarm(0); }
};

// The descriptor of the writing end of the pipe that `reading_end` belongs to, or -1.
static int writing_end_of(int reading_end) {
  struct stat wanted{};
  if (::fstat(reading_end, &wanted) < 0) return -1;
  for (int fd = 3; fd < 1024; ++fd) {
    struct stat found{};
    if (::fstat(fd, &found) == 0 && found.st_dev == wanted.st_dev && found.st_ino == wanted.st_ino &&
        (::fcntl(fd, F_GETFL) & O_ACCMODE) == O_WRONLY) {
      return fd;
    }
  }
  return -1;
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

TEST_CASE("TODO 2: on a full pipe the event is dropped, and pressed() still tells the truth") {
  const TimeLimit limit(stuck_writing);
  nk::FakeInput button;
  const int writing_end = writing_end_of(button.fd());
  expect(writing_end >= 0, "the test could not find the writing end of the pipe");
  // Behind the button's back, fill the pipe until the kernel says that there is no room.
  static const nk::EdgeEvent filler{};
  int filled = 0;
  while (::write(writing_end, &filler, sizeof filler) == sizeof filler) ++filled;
  expect(errno == EAGAIN, "the test could not fill the pipe");
  button.press();
  expect(button.pressed(), "press() on a full pipe: the event is dropped, but pressed() must be true all the same");
  button.release();
  expect(!button.pressed(), "release() on a full pipe: the event is dropped, but pressed() must be false all the same");
  int left = 0;
  nk::EdgeEvent event{};
  while (::read(button.fd(), &event, sizeof event) == sizeof event) ++left;
  expect(left == filled, "an event that finds no room is dropped, and nothing else in the pipe may change");
}

TEST_CASE("TODO 2: a write that fails for another reason is an exception") {
  nk::FakeInput button;
  const int writing_end = writing_end_of(button.fd());
  expect(writing_end >= 0, "the test could not find the writing end of the pipe");
  // Behind the button's back, the writing end becomes a descriptor that nobody may write to.
  const nk::UniqueFd read_only(::open("/dev/null", O_RDONLY | O_CLOEXEC));
  expect(::dup3(read_only.get(), writing_end, O_CLOEXEC) >= 0, "the test could not break the pipe");
  bool threw = false;
  try {
    button.press();
  } catch (const std::system_error&) {
    threw = true;
  }
  expect(threw, "write() failed with 'Bad file descriptor', and nobody was told. Only EAGAIN may be ignored");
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

// Puts a folder in the place of `fd`: poll() reports input there, and read() fails.
static void break_reading(int fd) {
  const nk::UniqueFd folder(::open("/", O_RDONLY | O_DIRECTORY | O_CLOEXEC));
  expect(::dup3(folder.get(), fd, O_CLOEXEC) >= 0, "the test could not break the descriptor");
}

// Does read_event() end with an exception, whichever it is?
static bool read_event_throws(nk::InputPin& button) {
  try {
    button.read_event();
  } catch (const std::exception&) {
    return true;
  }
  return false;
}

static std::optional<nk::EdgeEvent> interrupted_read_event(nk::InputPin& button) {
  interrupted_polls = 2;
  interrupted_reads = 2;
  std::optional<nk::EdgeEvent> event;
  std::string error;
  try {
    event = button.read_event();
  } catch (const std::system_error& e) {
    error = e.what();
  }
  interrupted_polls = 0;
  interrupted_reads = 0;
  expect(error.empty(), "a call failed with EINTR, which is harmless: call it again. But you threw: " + error);
  expect(event.has_value(), "read() failed with EINTR, and the waiting event was lost: call read() again");
  return event;
}

TEST_CASE("TODO 3: an interrupted read is repeated, any other trouble is an exception") {
  const TimeLimit limit(stuck_repeating);
  nk::FakeInput button;
  button.press();
  expect(interrupted_read_event(button)->pressed, "the event was a press");
  expect(::write(writing_end_of(button.fd()), "abc", 3) == 3, "the test could not write to the pipe");
  expect(read_event_throws(button), "read() brought 3 bytes. That is no event: compare with sizeof event, and throw");
  break_reading(button.fd());
  expect(read_event_throws(button), "read() failed with 'Is a directory', and nobody was told. Only EINTR may be repeated");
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
  const nk::UniqueFd line(new_line(5, false));
  line_for(5).active = true;
  expect(nk::detail::read_line(line.get()), mask_was_set ? "the line is active, but read_line() returned false"
                                                         : "values.mask must be 1: which line do you ask about?");
  line_for(5).active = false;
  expect(!nk::detail::read_line(line.get()), "the line is inactive, but read_line() returned true");
  values_fail = true;
  bool threw = false;
  try {
    nk::detail::read_line(line.get());
  } catch (const std::system_error&) {
    threw = true;
  }
  values_fail = false;
  expect(threw, "when the ioctl fails, read_line() must throw a std::system_error");
}

TEST_CASE("TODO 6: GpioOutput asks for an output and drives it") {
  set_calls = 0;
  nk::GpioOutput led(17, "/dev/null");
  CHECK_EQ(last_request.offsets[0], 17u);
  expect(last_request.config.flags == GPIO_V2_LINE_FLAG_OUTPUT, "GpioOutput needs GPIO_V2_LINE_FLAG_OUTPUT and nothing else");
  led.set(true);
  expect(set_calls == 1, "set() must make one GPIO_V2_LINE_SET_VALUES_IOCTL call");
  expect(mask_was_set, "values.mask must be 1: which line do you want to change?");
  expect(line_for(17).active, "set(true) must send bits = 1");
  expect(led.get(), "get() must be true after set(true)");
  led.set(false);
  expect(!line_for(17).active, "set(false) must send bits = 0");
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

TEST_CASE("TODO 6: each GpioOutput drives its own LED and no other") {
  const std::vector<unsigned> pins{17, 27, 22};
  std::vector<std::unique_ptr<nk::GpioOutput>> leds;
  for (const unsigned pin : pins) {
    leds.push_back(std::make_unique<nk::GpioOutput>(pin, "/dev/null"));
    expect(last_request.offsets[0] == pin, "GpioOutput(" + std::to_string(pin) + ") asked the chip for GPIO" +
                                               std::to_string(last_request.offsets[0]));
  }
  for (std::size_t lit = 0; lit < pins.size(); ++lit) {
    leds[lit]->set(true);
    for (std::size_t i = 0; i < pins.size(); ++i) {
      const std::string where = "with only GPIO" + std::to_string(pins[lit]) + " on, GPIO" + std::to_string(pins[i]);
      expect(line_for(pins[i]).active == (i == lit), where + " has the wrong value. Which descriptor does set() ask?");
      expect(leds[i]->get() == (i == lit), where + ": get() is wrong. Which descriptor does it ask?");
    }
    leds[lit]->set(false);
  }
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
  expect(attribute.attr.debounce_period_us == 7000, "for 7 ms, debounce_period_us must be 7000 microseconds, but it is " +
                                                        std::to_string(attribute.attr.debounce_period_us));
  expect(flags == (GPIO_V2_LINE_FLAG_INPUT | GPIO_V2_LINE_FLAG_BIAS_PULL_UP | GPIO_V2_LINE_FLAG_ACTIVE_LOW |
                   GPIO_V2_LINE_FLAG_EDGE_RISING | GPIO_V2_LINE_FLAG_EDGE_FALLING),
         "there is a flag too many: input, pull-up, active-low and the two edges are all");
  line_for(23).active = true;
  expect(button.pressed(), "the line is active, but pressed() is false");

  // The field has 32 bits. A time that doesn't fit is refused before anybody asks the kernel.
  for (const std::chrono::microseconds wrong : {-1us, 4'294'967'296us}) {
    const int before = requests;
    bool threw = false;
    try {
      const nk::GpioInput never(23, wrong, "/dev/null");
    } catch (const std::invalid_argument&) {
      threw = true;
    }
    expect(threw && requests == before, "a debounce time of " + std::to_string(wrong.count()) +
                                            " us must be refused. Is the given check still at the top?");
  }
  const nk::GpioInput longest(23, 4'294'967'295us, "/dev/null");
  CHECK_EQ(last_request.config.attrs[0].attr.debounce_period_us, 4'294'967'295u);
}

TEST_CASE("TODO 8: GpioInput gives each edge back once and never waits") {
  const TimeLimit limit(stuck_reading);
  nk::GpioInput button(23, 5ms, "/dev/null");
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
}

TEST_CASE("TODO 8: an interrupted read is repeated, any other error is an exception") {
  const TimeLimit limit(stuck_repeating);
  nk::GpioInput button(23, 5ms, "/dev/null");
  send_edge(GPIO_V2_LINE_EVENT_RISING_EDGE, 789);
  CHECK_EQ(interrupted_read_event(button)->timestamp_ns, std::uint64_t{789});
  break_reading(button.fd());
  expect(read_event_throws(button), "read() failed with 'Is a directory', and nobody was told. Only EINTR may be repeated");
}

TEST_CASE("TODO 8: half an event, or a line that has gone, is an exception") {
  const TimeLimit limit(stuck_reading);
  nk::GpioInput button(23, 5ms, "/dev/null");
  expect(::write(line_for(23).kernel_end.get(), "12345678", 8) == 8, "the test could not send 8 bytes");
  expect(read_event_throws(button), "read() brought 8 bytes. That is no event: compare with sizeof event, and throw");
  send_edge(GPIO_V2_LINE_EVENT_RISING_EDGE, 1000);
  line_for(23).kernel_end.reset();
  const auto last = button.read_event();
  expect(last.has_value() && last->timestamp_ns == 1000, "the line has gone, but one event was still waiting: return it");
  expect(read_event_throws(button), "the line has gone, but read_event() acts as if a new event could still come");
  bool threw = false;
  try {
    (void)nk::detail::has_input(button.fd());
  } catch (const std::exception&) {
    threw = true;
  }
  expect(threw, "the line has gone, and poll() reports POLLHUP without POLLIN. Is the given has_input() unchanged?");
}

int main() {
  std::cout << std::unitbuf;  // show each result at once, also if a later test hangs
  ::signal(SIGALRM, stuck);
  return nktest::run_all();
}
