# A button nobody has to press: fakes

**Where we are.** Lesson 8 put a panel between a program and its parts: `OutputPin` for an LED, `InputPin` for the button. The real parts stand behind it already. Now we put pretend ones there, so that a program can check itself: in a millisecond, without a finger, and as often as you like.

## Two jobs for a fake

> **Key term — fake:** a stand-in for a real part. It keeps the same promises, but needs no hardware.

A fake is not a cheap copy. It has two jobs: keep the promises of the panel, and make visible what a test wants to know.

**`nk::FakeOutput`** stores its state, and also a history of all `set()` calls. An LED can't tell you afterwards that it flickered. The fake can. If you ask for it, it also prints each *change*, so that you can follow a program without a breadboard:

| You write | You get |
|---|---|
| `nk::FakeOutput led;` | a silent one |
| `nk::FakeOutput led("red", true);` | one that prints `[red] ON` and `[red] off` |

The first argument is the name to print. The second is called `verbose`, and it switches the **printing** on. It is not the LED's first state: a new `FakeOutput` is always off.

**`nk::FakeInput`** has two extra functions, `press()` and `release()`. They are the finger. An event should come out of `read_event()`, once and in order. Pressing a button that is down already makes no event, because a real button can't do that either.

One promise is harder. `fd()` must return a descriptor that works with `poll`. A `bool` in memory has no descriptor. But there is something in the kernel that can play the part.

## A pipe plays the button

> **Key term — pipe:** a one-way tube held by the kernel, with a descriptor at each end. What is written into one end can be read from the other, in the same order.

You have used pipes in the terminal: the `|` between two commands is one. A program can also keep both ends for itself. `pipe2(ends, flags)` makes a pipe and fills in an array of two numbers: `ends[0]` for reading, `ends[1]` for writing.

```text
 press()                                    read_event()
    |                                            ^
    v                                            |
 write end ==[ pressed ][ released ][ ... ]==> read end
                 held by the kernel              |
                                              poll says:
                                          "you can read now"
```

`demos/pipe_events.cpp` tries it:

```cpp
// A pipe can play the part of a button: write a struct at one end, poll and read at the other.
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>
#include <iostream>

#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

struct Note {
  bool pressed;
  int number;
};

bool something_waits(int fd) {
  pollfd waiter{fd, POLLIN, 0};
  return poll(&waiter, 1, 0) > 0;  // timeout 0: look, but do not wait
}

int main() {
  int ends[2];
  if (pipe2(ends, O_CLOEXEC) < 0) nk::throw_errno("pipe2");
  const nk::UniqueFd reading(ends[0]);  // always the reading end first
  const nk::UniqueFd writing(ends[1]);

  std::cout << std::boolalpha << "anything there? " << something_waits(reading.get()) << "\n";
  for (int i = 1; i <= 2; ++i) {
    const Note note{i == 1, i};
    if (write(writing.get(), &note, sizeof note) < 0) nk::throw_errno("write");
  }
  std::cout << "anything there? " << something_waits(reading.get()) << "\n";

  while (something_waits(reading.get())) {
    Note note{};
    if (read(reading.get(), &note, sizeof note) != sizeof note) return 1;
    std::cout << "note " << note.number << ": " << (note.pressed ? "pressed" : "released") << "\n";
  }
  std::cout << "anything there? " << something_waits(reading.get()) << "\n";
  return 0;
}
```

```text
pi@sentinel:~/course/code $ ./build/m03/pipe_events
anything there? false
anything there? true
note 1: pressed
note 2: released
anything there? false
```

The whole struct goes in as bytes and comes out as the same struct. That is fine here, because the same program writes and reads it. A small write like this always arrives in one piece. To `poll`, the pipe looks exactly like a GPIO line with a note waiting.

A pipe has room for 64 KiB (65,536 bytes) on Linux. When it is full, `write` waits until somebody reads. In a test nobody would, and it would hang for ever. With the flag `O_NONBLOCK`, a full pipe makes `write` fail at once, with `errno` set to `EAGAIN`, "try again later". Our `FakeInput` then drops the event. The kernel's queue for a real pin has a limit as well.

## See it in C++

`demos/toggle.cpp` contains one small piece of logic. It is tried out with fakes first, and then used with real pins:

```cpp
// The same function runs with fake pins and with real ones.
//   toggle         check it with fakes
//   toggle real    then try it on the breadboard
#include <poll.h>
#include <iostream>
#include <string>

#include "nk/gpio.hpp"

// The logic: every press switches the LED over. It knows the two interfaces, and nothing
// about pins, chips or the kernel.
void toggle_on_press(nk::InputPin& button, nk::OutputPin& led) {
  while (const auto event = button.read_event()) {
    if (event->pressed) led.set(!led.get());
  }
}

bool works_with_fakes() {
  nk::FakeInput button;
  nk::FakeOutput led("green", true);
  button.press();
  button.release();
  toggle_on_press(button, led);
  const bool after_one = led.get();
  button.press();
  button.release();
  button.press();  // still held down
  toggle_on_press(button, led);
  std::cout << "set() was called " << led.history().size() << " times\n";
  return after_one && led.get() && led.history().size() == 3;
}

void run_on_real_pins() {
  nk::GpioInput button(23);
  nk::GpioOutput led(22);
  std::cout << "press the button; 10 quiet seconds end the program" << std::endl;
  pollfd waiter{button.fd(), POLLIN, 0};
  while (poll(&waiter, 1, 10'000) > 0) toggle_on_press(button, led);
  led.set(false);
}

int main(int argc, char** argv) {
  try {
    if (!works_with_fakes()) {
      std::cout << "the logic is wrong, so I leave the real pins alone\n";
      return 1;
    }
    std::cout << "the logic is right\n";
    if (argc > 1 && std::string(argv[1]) == "real") run_on_real_pins();
  } catch (const std::exception& e) {
    std::cerr << "toggle: " << e.what() << "\n";
    return 1;
  }
  return 0;
}
```

- `toggle_on_press` takes `InputPin&` and `OutputPin&`. The same function, without a changed letter, runs in both worlds.
- `while (const auto event = button.read_event())` runs as long as the `optional` holds something. The loop empties the queue and then stops by itself, because `read_event` never waits.
- `works_with_fakes` is a test. It presses, lets the logic run, and looks at the result.
- `led.history().size()` finds a fault that `get()` could miss. If the logic also reacted to releases, it would switch five times and not three.
- `main` runs the test **first**, also with `real`. Only if the logic is right are the real pins opened.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m03/toggle
[green] ON
[green] off
[green] ON
set() was called 3 times
the logic is right
```

Now `./build/m03/toggle real`. After the same lines it waits for your finger. Expected on the Pi: every press switches the green LED over, and letting go does nothing. After ten quiet seconds the LED goes off and the program ends.

**Now break it.** Make your own copy:

```text
pi@sentinel:~/course/code $ cp m03-gpio/demos/toggle.cpp ~/bench
pi@sentinel:~/course/code $ cd ~/bench
pi@sentinel:~/bench $ nano toggle.cpp
```

Remove the `if`, so that every event switches the LED:

```cpp
    led.set(!led.get());
```

Compile it, and start it with `real`:

```text
pi@sentinel:~/bench $ g++ -std=c++20 -I ~/course/code/netkit/include toggle.cpp -o toggle
pi@sentinel:~/bench $ ./toggle real
[green] ON
[green] off
[green] ON
[green] off
[green] ON
set() was called 5 times
the logic is wrong, so I leave the real pins alone
```

The program has ended. The LED on your breadboard never changed, and pressing the button does nothing, because the real pins were never opened. The mistake was found by a finger that doesn't exist. Go back with `cd ~/course/code`.

## What a fake can't tell you

That GPIO17 is at header pin 11. That the LED is the right way round. That the kernel accepts your request. For this you need the board:

| Question | Who answers it |
|---|---|
| Is my logic right? | a test with fakes |
| Are the wires right? | `gpioset` and `gpioget` |
| Is my request right? | your program on the real board |

> **Common mistake:** A fake that is kinder than the real part, for example one whose `read_event()` waits until something happens. The test passes, and on the board the program behaves differently. When you write a fake, start with the promises in the interface, and not with what is easy.

> **Pi 4B limit:** Tests with fakes run on any Linux computer, so you can check your logic on a train while the Pi stays at home. They also spare the board: a wrong loop that hammers a fake costs nothing.

> **On the bench:** Run `./build/m03/toggle real` and press quickly, ten times. Look at the LED right after the tenth press: it must be off, as at the beginning. (Ten seconds later the program switches it off in any case.) If it is lit, one press was lost or counted twice: try again, and count carefully. Then read lesson 7 once more.

## Check yourself

1. `button.press(); button.press(); toggle_on_press(button, led);` with a new `FakeInput` and a new `FakeOutput`. Is the LED on, and how long is `history()`?

<details><summary>Answer</summary>On, with one entry. The second <code>press()</code> changes nothing, so it makes no event. One press, one change.</details>

2. Why does `FakeInput` use a pipe, when a `std::vector` of events would also keep them in order?

<details><summary>Answer</summary>A vector has no descriptor. Programs wait for the button with <code>poll</code> on <code>fd()</code>, and the fake must keep that promise too. Otherwise you couldn't test the waiting part.</details>

3. All tests with fakes pass, and on the breadboard nothing happens. Where do you look?

<details><summary>Answer</summary>Not in the logic. Look at what the fakes replaced: the wiring, the pin numbers and the request to the kernel. Start with <code>gpioset</code>. If that works, the wires are right, and the request is left.</details>

## Recap

- Good fakes keep the same promises as the real part, and show what a test needs to see.
- A pipe gives a fake button a real descriptor, so `poll` works on it.
- Run the test first, and open the real pins only when the logic is right.

You have all the parts. In the tutorial you build a traffic light with a pedestrian button on these two panels, and in the lab you write the header behind them.
