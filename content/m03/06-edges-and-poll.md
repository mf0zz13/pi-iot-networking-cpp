# The kernel takes notes: edges and poll

**Where we are.** In lesson 5 your program looked at the button ten times a second. It missed short taps, and looking faster would keep the processor busy with nothing. The kernel is present whenever the voltage changes. So don't look. Let the kernel write it down, and sleep until there is something to read.

## A note on the door

You wait for a parcel. You could go to the window every minute. Or you sit down and read, and the bell calls you. And if you were in the shower, there is a note on the door: "9:42, parcel left with the neighbour". You learn what happened and when, even though you come late.

The kernel can do both for a pin: it writes a note at every change, and it wakes you.

> **Key term — edge:** the moment a signal changes. A **rising edge** goes from inactive to active, a **falling edge** goes back.

Mind the words "inactive" and "active". With `ACTIVE_LOW`, active means pressed. So for our button a rising edge is a **press**, although the voltage on the wire falls at that moment:

| Your finger | Voltage | With `ACTIVE_LOW`, the kernel reports |
|---|---|---|
| presses | falls to 0 V | rising edge |
| lets go | rises to 3.3 V | falling edge |

You ask for the notes with two more flags, `EDGE_RISING` and `EDGE_FALLING`. If you ask for one only, you get one kind only.

## The notes wait in a queue

Each note is a `gpio_v2_line_event`. You fetch it with an ordinary `read` on the line's descriptor. It holds the kind of edge and a time stamp in nanoseconds, taken from the kernel's monotonic clock (`steady_clock` in C++). So you know when the kernel noted the edge, even if your program looks much later.

The notes queue up while you are busy. For one line, the kernel keeps 16 of them by default. If more arrive unread, each new one takes the place of the **oldest**, so the latest 16 remain:

```text
 20 edges, nobody reads:

   1  2  3  4 | 5  6  7  ...  18  19  20
   thrown away|      what read gives you, 5 first
```

## poll: is there something to read?

If no note is there, `read` waits until one comes. A program that waits like this can do nothing else, not even give up after a while. So before you read, ask whether there is something:

```text
 pollfd waiter{ fd, POLLIN, 0 };
                |     |     |
                |     |     the kernel answers here
                |     "tell me when I can read"
                whom to watch

 poll(&waiter, 1, 10000)
               |    |
               |    wait at most this many milliseconds
               how many descriptors to watch
```

| `poll` returns | Meaning |
|---|---|
| more than 0 | there is news: look into `revents` |
| 0 | the time ran out |
| -1 | error, see `errno` |

While `poll` waits, your program sleeps and uses no processor time. With a timeout of 0 it only looks and doesn't wait at all.

Mind the first row. The number says how many descriptors have news, and not what the news is. That stands in the third field, `revents`, a row of switches like the flags in lesson 4:

| Switched on in `revents` | Meaning |
|---|---|
| `POLLIN` | something is there: a `read` will not wait |
| `POLLHUP`, `POLLERR` | the other end is gone, or broken |
| `POLLNVAL` | this is no open descriptor |

You asked for `POLLIN` only. The kernel reports the other three without being asked. Then no new event will come, and a program that looks only at the number would read again and again, and get nothing. So test the switch: `(waiter.revents & POLLIN) != 0`.

One error is harmless. `EINTR`, from module 01, means that the call was interrupted before anything happened. For `poll` and `read`, the right answer is to call again. The demo below is short and treats it like any other error: it says so and ends. From lesson 9 on, our programs call again.

`poll` does not care what is behind the descriptor. Keep that in mind. From module 07 on, it will be a conversation across the network.

## See it in C++

`demos/button_events.cpp` prints each event and the time since the one before:

```cpp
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
```

- `parse_ms` is `parse_number` from module 02 with other limits. `value` is unsigned, so a minus sign is refused, and `1.5` or `5x` as well, because something is left over. One minute as the upper limit also makes sure that `debounce_ms * 1000` fits into 32 bits.
- `config.flags` joins five flags with `|`: input, pull-up, active-low, and both edges.
- The block with `debounce_ms` deals with a fault of real buttons. It is the subject of lesson 7.
- `poll` comes before every `read`. When it returns 0, ten seconds were quiet, and the program ends. When it returns more, the program looks for `POLLIN` before it reads.
- `got != sizeof event` is the question from module 01: did `read` bring everything? Half an event would be a wrong time and a wrong button.
- `event.id == GPIO_V2_LINE_EVENT_RISING_EDGE` is the question "was it pressed?". There is no `!` anywhere: `ACTIVE_LOW` has done the turning.
- The gap is worked out from the two time stamps, and not from the moment at which the program prints.

## Run it

If you restarted the Pi at the end of lesson 5, you are in your home folder, so the first line takes you back. Press the button twice, slowly. Expected on the Pi, with your own times:

```text
pi@sentinel:~ $ cd ~/course/code
pi@sentinel:~/course/code $ ./build/m03/button_events
press the button; 10 quiet seconds end the program
pressed        0.000 ms later
released     187.383 ms later
pressed      648.361 ms later
released     197.826 ms later
done
```

Now show that the notes really wait. Start the program again, and press **Ctrl-Z**. The shell answers with `Stopped`: your program is frozen, and can't look at anything. Press the button **ten times**. Then type `fg` (foreground), which lets the program go on. Expected on the Pi: the notes appear all at once, and their gaps are the gaps between your presses.

Count the lines. Ten presses are 20 edges, and you get **16 lines**. The first two presses are missing. **Remember:** a program that comes late gets the latest 16 edges, not the first ones and not all of them.

```visual
file: sixteen-notes.html
caption: Watch the oldest note while the places are full. Which note will the program print first?
text: On the left is what the program button_events has: whether it is frozen or running, how many lines it has printed, and which note was the first and which the last. On the right is the button, and below it are the 16 places that the kernel has for notes. Each press makes two notes, one for pressing and one for letting go. There are six steps.
  Step 1: the program is frozen with Ctrl-Z. The first press brings notes 1 and 2.
  Step 2: presses 2 to 8 bring notes 3 to 16. All 16 places are taken. The oldest note is 1.
  Step 3: press 9 finds no free place. Its notes 17 and 18 take the places of notes 1 and 2. The oldest is now 3, and two notes are thrown away.
  Step 4: press 10 brings notes 19 and 20, which take the places of 3 and 4. The oldest is now 5. Four notes, from presses 1 and 2, are gone.
  Step 5: fg lets the program run again. It reads the oldest note that is left, number 5, and prints its first line.
  Step 6: it reads the other 15, from 6 to 20. It has printed 16 lines, and all places are empty.
```

> **Pi 4B limit:** Linux decides when your program runs, so a program can always come late. The kernel's part, which writes the note and the time, doesn't wait for your program. That is why you measure with the time stamp in the note, and never with a clock that you read afterwards.

> **On the bench:** Run `gpiomon -c gpiochip0 -b pull-up -l -p 5ms 23` and press the button. It makes the same request with a finished tool. If this tool sees your button and your own program doesn't, look at the code. If neither does, look at the wires. Stop `gpiomon` with Ctrl-C at the end. While it runs, it owns GPIO23, and the programs of the next lesson would get `Device or resource busy`.

## Check yourself

1. Your program sleeps for two seconds. Meanwhile somebody presses and lets go. Is the press lost?

<details><summary>Answer</summary>No. The kernel has two notes in its queue, with the times at which it happened. The next <code>poll</code> returns at once. Whether you still <em>want</em> a press from two seconds ago is a decision for your program.</details>

2. `poll(&waiter, 1, 0)` returns 0. What do you know?

<details><summary>Answer</summary>That no event is waiting right now. It is not an error. A <code>read</code> at this moment would wait until the next press.</details>

3. The request has `ACTIVE_LOW` and `EDGE_RISING`, but `EDGE_FALLING` was forgotten. What arrives when you press and let go?

<details><summary>Answer</summary>One event, for the press. Rising means from inactive to active, and active is pressed. The release is never reported.</details>

## Recap

- The kernel notes each edge with its time. With `ACTIVE_LOW`, rising means pressed.
- 16 notes wait for one line. When more come, the oldest are lost.
- `poll` sleeps until there is news, or until the time is up. `POLLIN` in `revents` says that you can read.

In the output above, each press gave exactly one event. That was the work of the block with `debounce_ms`. Without it, one press can give five.
