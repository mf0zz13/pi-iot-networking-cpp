# A button nobody has to press: interfaces and fakes

**Where we are.** In lessons 3 and 4 you drove an LED and listened to a button with raw `ioctl` calls. It works, but there is a new problem. To check a program that uses the button, somebody has to sit there and press it, and watch the LED. You won't do that after every change, and a program that nobody checks is a program with bugs.

## The flight simulator

Pilots practise engine failures in a simulator. The cockpit is the same: same levers, same displays. Only what is behind the panel differs. That works because the pilot deals with the panel, never with the engine directly.

We need such a panel for our parts. The program holds on to the panel. Behind it there is either a real pin or a pretend one.

## An interface in C++

What does a program need from an LED? Switch it, and ask whether it is on. This is the panel:

```cpp
struct OutputPin {
  virtual ~OutputPin() = default;
  virtual void set(bool on) = 0;
  virtual bool get() const = 0;
};
```

> **Key term — virtual function:** a function whose version is chosen while the program runs, by the object that is really there, and not by the type written in the code.

> **Key term — interface:** a class with only such functions and no code of its own. `= 0` means: "I have no version of this; every class built on me must bring one." You cannot create an `OutputPin` itself.

A class that fills in the interface inherits from it, and marks its functions with `override`:

```cpp
class GpioOutput : public OutputPin {
 public:
  void set(bool on) override;       // asks the kernel
  bool get() const override;
  ...
};
```

`override` makes the compiler check that there really is such a function in the base class. Without it, a small spelling mistake creates a second, unrelated function, and nobody tells you.

```text
              your program's logic
                       |
           knows only  v
        +--------------+--------------+
        |  OutputPin  /  InputPin     |   the panel
        +------+---------------+------+
               |               |
      GpioOutput, GpioInput   FakeOutput, FakeInput
               |               |
          the kernel        memory and a pipe
               |
          LED, button
```

> **Coming from C#:** `OutputPin` is what you know as `interface IOutputPin`. Two differences. A C++ interface needs the line `virtual ~OutputPin() = default;`. Without it, deleting a `GpioOutput` through a pointer to `OutputPin` would not run the right destructor, and the pin would never be given back. And you must pass it by reference (`OutputPin&`) or through a pointer such as `std::unique_ptr<OutputPin>`, never by value.

The panel for the button is `InputPin`:

| Function | Promise |
|---|---|
| `bool pressed()` | the state right now |
| `int fd() const` | a descriptor that `poll` can watch |
| `std::optional<EdgeEvent> read_event()` | the next edge, or `nullopt` if none waits. **Never waits itself** |

`EdgeEvent` has two fields: `pressed` (true for down, false for up) and `timestamp_ns`.

## What makes a good fake

A fake is not a cheap copy of the real thing. It has two jobs: keep the same promises, and make things visible that a test wants to know.

**`FakeOutput`** stores its state, and also a history of all `set()` calls. An LED can't tell you afterwards that it flickered. The fake can. If asked, it also prints each *change*, such as `[red] ON`, so that you can follow a program without a breadboard. You ask when you create it: `nk::FakeOutput led("red", true)`. The first argument is the name to print. The second is called `verbose`, and it switches the printing on. It is not the LED's first state: a new `FakeOutput` is always off. Without arguments you get a silent one.

**`FakeInput`** has two extra functions, `press()` and `release()`. They are the finger. An event should come out of `read_event()`, once and in order. Pressing a button that is down already makes no edge, because a real button can't do that either.

One promise is harder: `fd()` must return a descriptor that works with `poll`. A flag in memory has no descriptor. But there is something in the kernel that can play the part.

> **Key term — pipe:** a one-way tube held by the kernel, with a descriptor at each end. What is written into one end can be read from the other, in the same order.

You have used pipes in the terminal: the `|` between two commands is one. A program can also keep both ends for itself. The function `pipe2(ends, flags)` makes one, and fills in an array of two numbers: `ends[0]` for reading, `ends[1]` for writing. `demos/pipe_events.cpp` tries it:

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

The whole struct goes in as bytes and comes out as the same struct. That is fine here, because the same program writes and reads it. A small write like this always arrives in one piece. To `poll`, the pipe looks exactly like a GPIO line with an event waiting.

A pipe has room for 64 KiB (65,536 bytes) on Linux. When it is full, `write` waits until somebody reads. In a test nobody would, and it would hang for ever. With the flag `O_NONBLOCK`, a full pipe makes `write` fail at once, with `errno` set to `EAGAIN`, "try again later". Our `FakeInput` then drops the event. The kernel's queue for real pins has a limit as well.

## See it in C++

`demos/toggle.cpp` contains one small piece of logic, tried out with fakes and then used with real pins. Like `led_walk`, it is built with the finished header from `netkit/include`:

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

- `toggle_on_press` takes `InputPin&` and `OutputPin&`. It doesn't know what is behind them. That is why the same function, without a changed letter, runs in both worlds.
- `while (const auto event = button.read_event())` runs as long as the `optional` holds something. The loop empties the queue and then stops by itself, because `read_event` never waits.
- `works_with_fakes` is a test. It presses, lets the logic run, and looks at the result. The whole check takes less than a millisecond.
- `led.history().size()` finds a fault that `get()` would miss. If the logic also reacted to releases, it would switch five times instead of three.
- `run_on_real_pins` is short and dull. That is the goal: everything that needs thinking is in the part you can test.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m03/toggle
[green] ON
[green] off
[green] ON
set() was called 3 times
the logic is right
pi@sentinel:~/course/code $ ./build/m03/toggle real
```

After the check, `real` waits for your finger. Expected on the Pi: every press switches the green LED over, and letting go does nothing. After ten quiet seconds the LED goes off and the program ends.

Now break it. In `toggle_on_press`, remove the `if` and always switch. Build and run again. Before you do: what will the program say, and will it touch the real LED?

<details><summary>Answer</summary>It reports 5 calls of <code>set()</code>, says <code>the logic is wrong, so I leave the real pins alone</code>, and stops. The LED on the board never changes. Put the <code>if</code> back afterwards.</details>

What can a fake *not* tell you? That GPIO17 is on pin 11. That the LED is the right way round. That the kernel accepts your request. For this you need the board. Fakes test your logic, `gpioset` tests your wiring, and between them little is left to guess.

> **Pi 4B limit:** Tests with fakes also save the board. A program with a wrong loop that hammers a fake costs nothing. And the tests run on any Linux computer, so you can check your logic on a train while the Pi stays at home.

> **On the bench:** Run `./build/m03/toggle real` and press quickly, ten times. The LED must end in the state it began with, off. If it ends lit, one press was lost or counted twice: try again, and count carefully. Then read lesson 4 on bouncing once more.

## Check yourself

1. You write `void set(bool on) const override` in `FakeOutput`. The compiler refuses. Why is that good?

<details><summary>Answer</summary><code>OutputPin</code> has <code>set(bool)</code> without <code>const</code>, so yours is a different function. <code>override</code> catches the mistake. Without the word, the interface's <code>set</code> would still have no version, and you would get a more confusing error later.</details>

2. Why does `FakeInput` use a pipe, when a `std::vector` of events would also keep them in order?

<details><summary>Answer</summary>A vector has no descriptor. Programs wait for the button with <code>poll(fd())</code>, and the fake must keep that promise too. Otherwise you couldn't test the waiting part.</details>

3. All tests with fakes pass, and on the breadboard nothing happens. Where do you look?

<details><summary>Answer</summary>Not in the logic. Look at what the fakes replaced: the wiring, the pin numbers and the request to the kernel. Start with <code>gpioset</code>. If that works, the wires are right, and the request is left.</details>

## Recap

- An interface with virtual functions separates what a program wants from who does it.
- Good fakes keep the same promises as the real part, and show what a test needs to see.
- A pipe gives a fake button a real descriptor, so `poll` works on it.

You have all the parts. In the tutorial you build a traffic light with a pedestrian button on these two interfaces, and in the lab you write the header behind them.
