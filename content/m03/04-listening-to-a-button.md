# Listening to a button: pull-ups, edges and poll

**Where we are.** In lesson 3 you asked the kernel for a line and drove it as an output. Your button sits between GPIO23 and GND, and hasn't been asked anything yet. Reading it takes one more idea from electricity, one from mechanics, and one new system call.

## A door that nobody holds

An input pin does not push or pull. It looks at the voltage on its wire: near 3.3 V reads as high, near 0 V as low.

With the button pressed, the wire is connected to GND, so the pin reads low. And with the button open? Then the wire leads nowhere. Think of a swing door with no latch: every draught moves it. A pin that nothing holds picks up tiny disturbances from the air and from your hand, and reads high and low at random. This is called a **floating** input.

The door needs a weak spring that holds it in one position, and that a hand can easily overcome.

> **Key term — pull-up resistor:** a large resistor from the pin to 3.3 V. It holds the pin high while nothing else is connected. The Pi has one inside for each GPIO pin, and you switch it on with a flag.

There is a pull-*down* inside as well, a weak spring to the other side. After power-on, GPIO23 has that one switched on. It is the wrong one for our button: open would read low, exactly like pressed. So always ask for the pull-up, and never rely on what a pin happens to be set to.

```text
          inside the Pi         on the breadboard
      3.3 V
        |
     [ ~50 kΩ ]  the pull-up
        |
 pin ---+------ header pin 16 ----[ button ]---- GND
        |
     reads the voltage here

 button open:     pulled up to 3.3 V      reads HIGH
 button pressed:  connected to 0 V        reads LOW
```

While you press, a current flows from 3.3 V through the pull-up to GND. Ohm's law: 3.3 V / 50,000 Ω = 0.07 mA. That is why the button needs no resistor of its own.

> **Pi 4B limit:** This is only true for an input. If a program made GPIO23 an *output*, set it high, and you pressed the button, the pin would be connected straight to GND with no resistor in between. Drive strength would not save it. So in this course GPIO23 is never requested as an output, and never set with `gpioset`.

## Pressed means low

Look at the drawing again: pressed is low and released is high. That is the wrong way round for our heads.

> **Key term — active-low:** a signal that means "yes" when the voltage is low.

You could write `!` in front of every reading, and one day forget one. It is better to tell the kernel once. With the flag `GPIO_V2_LINE_FLAG_ACTIVE_LOW`, the kernel turns the value round for you. From then on 1 means pressed, everywhere.

## Waiting without staring

You could read the pin in a loop, as fast as possible. That keeps one processor core fully busy to find out that nothing has happened. Reading only ten times a second is cheaper, but misses quick presses.

The kernel offers something better. It watches the line for you and makes a note of each change.

> **Key term — edge:** the moment a signal changes. A **rising edge** goes from inactive to active, a **falling edge** goes back. With `ACTIVE_LOW`, rising means "pressed" and falling means "released".

You ask for the notes with two more flags. Each note is a `gpio_v2_line_event`, and you fetch it with an ordinary `read` on the line's descriptor. It holds the kind of edge and a time stamp in nanoseconds, taken from the kernel's monotonic clock (`steady_clock` in C++). So you know when the edge happened, even if your program looks much later. The notes queue up while you are busy. For one line, the kernel keeps 16 by default. If more arrive unread, the oldest are lost.

If no note is there, `read` waits until one comes. A program that waits like this can do nothing else, not even give up after a while. So before you read, ask whether there is something to read:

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
| more than 0 | something is there: a `read` will not wait |
| 0 | the time ran out |
| -1 | error, see `errno` |

One error is harmless. `EINTR`, from module 01, means that the call was interrupted before anything happened. For `poll` and `read`, the right answer is to call again. The demo below is short and treats it like any other error. In the lab, `read` gets a loop that tries again.

A timeout of 0 means "only look, don't wait". While `poll` waits, your program sleeps and uses no processor time.

`poll` does not care what is behind the descriptor. Remember that. In module 07, it could be a conversation across the network.

## One press, many edges

A button is two pieces of springy metal. When they meet, they bounce, like a ball on the floor. For a few thousandths of a second the contact opens and closes several times:

```text
 what your finger does
 released ------+
                |
 pressed        +-------------------------------

 what the wire does
 released ------+  +-+ +-+
                |  | | | |
 pressed        +--+ +-+ +----------------------
                |<------>|
                 up to a few milliseconds
```

Your finger pressed once. The kernel, which is fast and honest, reports five edges.

> **Key term — debouncing:** ignoring changes until the level has been stable for a short time.

The kernel can do that too. You add a debounce time to the request, and it reports an edge only when the level has stayed the same for that long. We use 5 ms: longer than most buttons bounce, and far too short for you to notice. The time stamp is then taken when the level has proved stable, so it is about 5 ms late, for presses and releases alike.

> **Pi 4B limit:** Why let the kernel do it, and not the program? Linux is not real-time. Your program may be asleep while the contact bounces. The kernel is there when the edge happens, so its time stamps and its debouncing are better than anything you could do afterwards.

## See it in C++

`demos/button_events.cpp` prints each event and the time since the one before:

```cpp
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
```

- `config.flags` joins five flags with `|`: input, pull-up, active-low, and both edges. Leave one out, and the button behaves in a strange way. You will see each of these faults in the lab.
- The debounce time does not fit into a flag, because it is a number. It goes into `attrs`, the list of extra settings in the config. `num_attrs = 1` says how many entries are used. If you forget it, the kernel ignores the list and does not complain. In each entry, `attr.id` says which setting it is, and `attr.debounce_period_us` holds the value. `mask = 1` says that the entry is for the first line, as in lesson 3. The unit is **microseconds**.
- `request_button` returns a `UniqueFd`. The chip is closed at the end of the function, and the line lives on in the caller.
- `poll` comes before every `read`. When it returns 0, ten seconds were quiet, and the program ends.
- `event.id == GPIO_V2_LINE_EVENT_RISING_EDGE` is the question "was it pressed?". There is no `!` anywhere: `ACTIVE_LOW` has done the turning.

## Run it

Press the button twice, slowly. Expected on the Pi, with your own times:

```text
pi@sentinel:~/course/code $ ./build/m03/button_events
press the button; 10 quiet seconds end the program
pressed        0.000 ms later
released     187.402 ms later
pressed      644.918 ms later
released     201.336 ms later
done
```

Now run `./build/m03/button_events 0`, without debouncing, and press a few times. Look for extra lines with gaps far below a millisecond. Some buttons bounce at each press, some only now and then, and mostly when you press slowly or let go. Pressing ten times and seeing no bounce doesn't mean that the button has none.

If something looks wrong, use this table. Shut down and unplug before you move a wire.

| What you see | Likely cause |
|---|---|
| No events at all | the button's wire is not on header pin 16, or row 26 has no way to the − rail |
| Events without touching the button | the button's legs are in the wrong rows, or a loose wire |
| `pressed` when you let go | the `ACTIVE_LOW` flag is missing |
| Always pressed, no events | the pull-up flag is missing, or both wires are on legs of the same contact; use the diagonal ones, 24e and 26f |

> **On the bench:** Run `gpiomon -c gpiochip0 -b pull-up -l -p 5ms 23` and press the button. It is the same request with a finished tool: `-b` is the pull-up, `-l` is active-low, `-p` is the debounce time. If this tool sees your button and your own program doesn't, look at the code. If neither does, look at the wires.

## Check yourself

1. The pull-up flag is missing, and everything else is right. What happens when the button is pressed, and what when it is open?

<details><summary>Answer</summary>Pressed works: the wire is connected to GND and reads low. Open is the problem, because nothing pulls the pin high. After power-on, the Pi's pull-down holds GPIO23 low, so the button looks pressed all the time and there are no events. With no resistor active at all, the pin floats, and you get events that nobody caused.</details>

2. Your program sleeps for two seconds. Meanwhile somebody presses and lets go. Is the press lost?

<details><summary>Answer</summary>No. The kernel has two events in its queue, with the times at which they happened. The next <code>poll</code> returns at once. Whether you still <em>want</em> a press from two seconds ago is a decision for your program.</details>

3. `poll(&waiter, 1, 0)` returns 0. What do you know?

<details><summary>Answer</summary>That no event is waiting right now. It is not an error. A <code>read</code> at this moment would wait until the next press.</details>

## Recap

- A pull-up holds the open button high, pressing pulls it low, and `ACTIVE_LOW` turns that into "1 means pressed".
- The kernel records edges with time stamps, and `poll` tells you whether one is waiting.
- Contacts bounce. Let the kernel debounce, with a time in microseconds.

You can now test a button by pressing it. But who presses it 500 times, in the middle of the night, to check your latest change? The next lesson makes a button that needs no finger.
