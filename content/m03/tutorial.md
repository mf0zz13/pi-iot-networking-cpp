# Tutorial: a traffic light with a button

You are going to build a street crossing. The light shows green for the cars, then yellow, then red so that people can cross. A pedestrian can press the button to shorten the green. It is a small program with a real question in it: which presses count?

You need the Pi with the circuit from lesson 3, exactly as it is. There is nothing new to wire.

> **Safety:** Compare before you start: red on GPIO17 (pin 11), yellow on GPIO27 (pin 13), green on GPIO22 (pin 15), button on GPIO23 (pin 16), ground rail on pin 14. If you have to move a wire, `sudo poweroff` and unplug first.

**No breadboard yet?** Put `NK_SIM=1` in front of the program, as in `NK_SIM=1 ./crossing`. It then uses the fakes and prints `[red] ON` in place of light. Do the same on any computer that is not this Pi.

The program uses the finished `nk/gpio.hpp` from `netkit/include`. You will write that header yourself in the lab, so please don't read its code yet. All you need is lessons 8 and 9: `OutputPin`, `InputPin`, and the four classes behind them.

Work in your own file:

```text
pi@sentinel:~ $ mkdir -p ~/bench
pi@sentinel:~ $ cd ~/bench
pi@sentinel:~/bench $ nano crossing.cpp
```

After **every** change, save and compile again with this command. It should print nothing:

```sh
g++ -std=c++20 -Wall -Wextra -Wpedantic -g -I ~/course/code/netkit/include crossing.cpp -o crossing
```

If the program behaves as before your change, you left this out. The finished version is `~/course/code/m03-gpio/tutorial/crossing.cpp`, in case you get lost.

## Step 1: Three lights, real or pretended

**Goal.** Open the three LEDs behind the panel, and switch one on.

```cpp
#include <poll.h>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <thread>

#include "nk/gpio.hpp"

using namespace std::chrono_literals;
using std::chrono::milliseconds;
using std::chrono::steady_clock;

struct Lights {
  std::unique_ptr<nk::OutputPin> red, yellow, green;
};

bool simulated() {
  const char* value = std::getenv("NK_SIM");
  return value != nullptr && std::string_view(value) == "1";
}

std::unique_ptr<nk::OutputPin> open_led(unsigned line, const std::string& name) {
  if (simulated()) return std::make_unique<nk::FakeOutput>(name, true);
  return std::make_unique<nk::GpioOutput>(line);
}

int main() {
  try {
    Lights lights{open_led(17, "red"), open_led(27, "yellow"), open_led(22, "green")};
    lights.green->set(true);
    std::this_thread::sleep_for(2s);
    lights.green->set(false);
  } catch (const std::exception& e) {
    std::cerr << "crossing: " << e.what() << "\n";
    return 1;
  }
  return 0;
}
```

**Run it.** Expected on the Pi: `./crossing` lights the green LED for two seconds. With the fakes, you see this:

```text
pi@sentinel:~/bench $ NK_SIM=1 ./crossing
[green] ON
[green] off
```

**Why.** `std::getenv` reads an **environment variable**, a named text that the shell passes to a program. `NK_SIM=1` in front of a command sets one for that command only. The function returns a null pointer if there is none, so we check that first.

`open_led` is the only place that knows whether the pins are real. It returns a `unique_ptr` to the *interface*. The rest of the program can't tell the difference, and shouldn't.

## Step 2: One light at a time

**Goal.** A function that shows one colour and makes sure that the others are off. Put it above `main`:

```cpp
// Never more than one LED at a time: everything off first, then the one we want.
void show(Lights& lights, nk::OutputPin& wanted) {
  for (nk::OutputPin* led : {lights.red.get(), lights.yellow.get(), lights.green.get()}) {
    if (led != &wanted) led->set(false);
  }
  wanted.set(true);
}
```

In `main`, replace the three lines below `Lights lights{…}`:

```cpp
    show(lights, *lights.green);
    std::this_thread::sleep_for(1s);
    show(lights, *lights.yellow);
    std::this_thread::sleep_for(1s);
    show(lights, *lights.red);
    std::this_thread::sleep_for(1s);
    lights.red->set(false);
```

**Run it.** Green, yellow, red, one second each, then dark:

```text
pi@sentinel:~/bench $ NK_SIM=1 ./crossing
[green] ON
[green] off
[yellow] ON
[yellow] off
[red] ON
[red] off
```

**Why.** `show` switches off all but the wanted LED, and only then switches that one on. The order is a choice. Off first means that two lights are never on together, not even for a moment. At a crossing, red and green together would be dangerous. The output shows it: each `off` stands before the next `ON`.

`lights.red.get()` borrows the plain pointer from its owner. `&wanted` is the address of the lamp we want, so the comparison asks: is this the same lamp?

## Step 3: Wait for a press, but not for ever

**Goal.** Wait until the button goes down, or until a time limit has passed. Add below `show`:

```cpp
// Waits until the button goes down, or until `limit` has passed.
bool wait_for_press(nk::InputPin& button, milliseconds limit) {
  const auto deadline = steady_clock::now() + limit;
  for (;;) {
    while (const auto event = button.read_event()) {
      if (event->pressed) return true;
    }
    const auto left = std::chrono::ceil<milliseconds>(deadline - steady_clock::now());
    if (left <= 0ms) return false;
    pollfd waiter{button.fd(), POLLIN, 0};
    if (poll(&waiter, 1, static_cast<int>(left.count())) < 0 && errno != EINTR) nk::throw_errno("poll");
  }
}
```

To try it, put these lines at the end of the `try` block:

```cpp
    if (!simulated()) {
      nk::GpioInput button(23);
      std::cout << "press within 5 seconds" << std::endl;
      std::cout << (wait_for_press(button, 5s) ? "pressed" : "nobody came") << "\n";
    }
```

**Run it** three times, on the board:

1. Press as soon as the message appears. Expected on the Pi: `pressed`, at once.
2. Don't press at all. Expected on the Pi: `nobody came`, after five seconds.
3. Press and hold the button while the lights are still running, and let go after the message has appeared. Expected on the Pi: `nobody came`, after five seconds.

**Why.** The third try shows why the function needs a loop. Letting go is an edge too, so it wakes `poll`. If we returned `true` whenever `poll` reports something, letting go would count as a press. So we fetch the events, look at each one, and go back to waiting.

But waiting how long? Not five seconds again. That is why there is a `deadline`, a fixed point in time, and the rest is worked out anew in each turn. `ceil` rounds up to whole milliseconds. Rounding down would give 0 at the end, and the function would give up a fraction of a millisecond too early.

The deadline also takes care of `EINTR` from lesson 6. If `poll` is interrupted, the loop turns once more and waits for what is left. The interruption neither ends the wait nor makes it longer.

Remove the test lines again.

## Step 4: One round, and the press that came too late

**Goal.** Put the parts together. First the times, below `Lights`:

```cpp
struct Times {
  milliseconds min_green, more_green, yellow, red;
};
```

Then, below `wait_for_press`:

```cpp
void forget_old_presses(nk::InputPin& button) {
  while (button.read_event()) {
  }
}

// One round: green, yellow, red. Returns true if a pedestrian cut the green short.
bool one_round(Lights& lights, nk::InputPin& button, const Times& times) {
  lights.red->set(false);      // here the last red ends,
  forget_old_presses(button);  // and every press up to now belongs to it
  show(lights, *lights.green);
  std::this_thread::sleep_for(times.min_green);
  const bool asked = wait_for_press(button, times.more_green);
  show(lights, *lights.yellow);
  std::this_thread::sleep_for(times.yellow);
  show(lights, *lights.red);
  std::this_thread::sleep_for(times.red);
  return asked;
}
```

**Run it.** Compile only; there should be no warnings. You run it in the next step, once there is a button to pass in.

**Why.** Green has two parts. The first, `min_green`, always runs in full. The second, `more_green`, ends early if somebody presses. Follow a press through a round with the times of the next step:

| Pressed during | What the program is doing | What becomes of the press |
|---|---|---|
| the first 3 s of green | sleeping | it waits in the queue, and ends the green as soon as the 3 s are over |
| the next 5 s of green | `wait_for_press` | it ends the green at once |
| yellow or red | sleeping | it waits in the queue, and is forgotten when red ends |

The first row is what we want. Cars get at least three seconds, and the pedestrian's wish is remembered.

In the last row the same queue works against us. Somebody presses during red, crosses, and is gone. Without `forget_old_presses`, that old press would cut the **next** green short, for nobody. The queue keeps the latest 16 edges, however old they are. Which of them still matter is for you to decide.

So where is the border between two rounds? The first three lines of `one_round` draw it: red goes off, the queue is emptied, green comes on. The order matters. If we emptied the queue at the end of the last round, while red is still lit, a press between that moment and the change of the light would slip through and count for the next green. Now every press that the kernel has reported before red is off belongs to the old round. (With debouncing, the report comes about 5 ms after the finger. Nobody at a crossing will notice.)

## Step 5: Run the crossing

**Goal.** Four rounds, with the real button or with a pretend one.

In the simulation nobody is there to press, and `one_round` is busy all the time. So who should press during green? The green LED. It is behind an interface, so we can put anything there, even an LED with a plan. Add this above `main`:

```cpp
// A fake with a plan: somebody presses the button while this LED is lit, right after it goes on
// or right before it goes off.
class PresserLed : public nk::FakeOutput {
 public:
  PresserLed(nk::FakeInput& button, const std::string& name = "", bool verbose = false)
      : nk::FakeOutput(name, verbose), button_(button) {}

  bool after_on = false;
  bool before_off = false;

  void set(bool on) override {
    const bool goes_on = on && !get();
    const bool goes_off = !on && get();
    if (goes_off && before_off) tap();
    nk::FakeOutput::set(on);
    if (goes_on && after_on) tap();
  }

 private:
  void tap() {
    button_.press();
    button_.release();
  }
  nk::FakeInput& button_;
};
```

And below it, `run`:

```cpp
void run() {
  Lights lights{open_led(17, "red"), open_led(27, "yellow"), open_led(22, "green")};
  std::unique_ptr<nk::InputPin> button;
  PresserLed* pretend = nullptr;  // only in simulation: the green LED that can press the button
  if (simulated()) {
    auto fake_button = std::make_unique<nk::FakeInput>();
    auto fake_green = std::make_unique<PresserLed>(*fake_button, "green", true);
    pretend = fake_green.get();
    lights.green = std::move(fake_green);
    button = std::move(fake_button);
  } else {
    button = std::make_unique<nk::GpioInput>(23);
  }

  const Times times{3s, 5s, 1s, 3s};
  for (int round = 1; round <= 4; ++round) {
    if (pretend != nullptr) pretend->after_on = (round == 2);
    const auto start = steady_clock::now();
    const bool asked = one_round(lights, *button, times);
    const auto took = std::chrono::round<std::chrono::seconds>(steady_clock::now() - start);
    std::cout << "round " << round << ": " << took.count() << " s"
              << (asked ? ", a pedestrian pressed" : "") << std::endl;
  }
  lights.red->set(false);
}
```

In `main`, the `try` block shrinks to one line:

```cpp
    run();
```

**Run it.** In the simulation, the green LED presses the button as it goes on in round 2. `2>/dev/null` throws away standard error, where the fakes print:

```text
pi@sentinel:~/bench $ NK_SIM=1 ./crossing 2>/dev/null
round 1: 12 s
round 2: 7 s, a pedestrian pressed
round 3: 12 s
round 4: 12 s
```

Check the numbers with the table. Without a press: 3 + 5 + 1 + 3 = 12 s. With an early press the second part of green falls away: 3 + 1 + 3 = 7 s.

Now on the breadboard, with `./crossing`. Expected on the Pi: a press during green ends it, but never before three seconds are over. A press during red changes nothing, neither in this round nor in the next. Try a press shortly before red ends, too.

**Why.** `PresserLed` inherits everything from `FakeOutput` and changes one thing: at the right moment it presses the button. `one_round` calls `set(true)` on something that it believes to be a green LED. That is what the interface is for. It can also press right before it goes off, and step 6 needs that.

`pretend` is a second, borrowed pointer to this LED. The `unique_ptr` in `lights` is the owner. We need the borrowed one to give the LED its plan, because `OutputPin` has no `after_on`: the interface contains only what a real LED can do as well.

`std::chrono::round` turns the measured time into the nearest whole second. (`duration_cast` would cut 11.9 s down to 11.)

The program ends after four rounds, and the last line switches off the red LED. If you stop it earlier with Ctrl-C, that line never runs, and an LED may stay lit. `gpioset -c gpiochip0 -t 0 17=0` helps, with 27 or 22 for the others. In module 14 you will learn to tidy up after Ctrl-C.

> **Pi 4B limit:** The phases are measured in seconds, and nobody notices if one takes a few milliseconds more. We chose these times knowing that Linux is not real-time. A program that needed a pulse of exactly 20 microseconds would need another design.

## Step 6: A test that presses at the right moment

**Goal.** Check all of this in a fraction of a second, without a finger. The difficult case is the press *during red*, and most of all the one at its last moment. No finger hits that reliably, and `PresserLed` does.

Add the test above `run`, with very short times:

```cpp
bool expect(bool ok, const std::string& what) {
  std::cout << (ok ? "  ok    " : "  FAIL  ") << what << "\n";
  return ok;
}

struct Result {
  bool asked;
  milliseconds took;
};

Result timed_round(Lights& lights, nk::InputPin& button, const Times& times) {
  const auto start = steady_clock::now();
  const bool asked = one_round(lights, button, times);
  return {asked, std::chrono::floor<milliseconds>(steady_clock::now() - start)};
}

bool test_logic() {
  const Times quick{5ms, 40ms, 5ms, 5ms};  // 55 ms without a press, 15 ms with an early one
  bool ok = true;
  {
    nk::FakeInput button;
    Lights lights{std::make_unique<nk::FakeOutput>(), std::make_unique<nk::FakeOutput>(),
                  std::make_unique<nk::FakeOutput>()};
    const Result round = timed_round(lights, button, quick);
    ok &= expect(!round.asked && round.took >= 55ms, "nobody presses: the round takes its full time");
    ok &= expect(lights.red->get() && !lights.yellow->get() && !lights.green->get(),
                 "a round ends with red alone");
  }
  {
    nk::FakeInput button;
    auto green = std::make_unique<PresserLed>(button);
    green->after_on = true;
    Lights lights{std::make_unique<nk::FakeOutput>(), std::make_unique<nk::FakeOutput>(), std::move(green)};
    const Result round = timed_round(lights, button, quick);
    ok &= expect(round.asked, "a press during green cuts it short");
    ok &= expect(round.took >= 15ms, "but the first part of green runs in full");
  }
  for (const bool late : {false, true}) {
    nk::FakeInput button;
    auto red = std::make_unique<PresserLed>(button);
    red->after_on = !late;
    red->before_off = late;
    Lights lights{std::move(red), std::make_unique<nk::FakeOutput>(), std::make_unique<nk::FakeOutput>()};
    one_round(lights, button, quick);
    const Result next = timed_round(lights, button, quick);
    ok &= expect(!next.asked && next.took >= 55ms, late ? "nor does one at the last moment of red"
                                                        : "a press during red does not cut the next green");
  }
  return ok;
}
```

Last, `main` gets its final form:

```cpp
int main(int argc, char** argv) {
  try {
    if (argc > 1 && std::string_view(argv[1]) == "test") return test_logic() ? 0 : 1;
    run();
  } catch (const std::exception& e) {
    std::cerr << "crossing: " << e.what() << "\n";
    return 1;
  }
  return 0;
}
```

**Run it.**

```text
pi@sentinel:~/bench $ ./crossing test
  ok    nobody presses: the round takes its full time
  ok    a round ends with red alone
  ok    a press during green cuts it short
  ok    but the first part of green runs in full
  ok    a press during red does not cut the next green
  ok    nor does one at the last moment of red
```

A test that has never failed proves little. Put `//` in front of the line `forget_old_presses(button);`, compile, and run the test again:

```text
pi@sentinel:~/bench $ ./crossing test
  ok    nobody presses: the round takes its full time
  ok    a round ends with red alone
  ok    a press during green cuts it short
  ok    but the first part of green runs in full
  FAIL  a press during red does not cut the next green
  FAIL  nor does one at the last moment of red
```

Take the `//` away again. Now do the same with the line that sleeps for `times.min_green`:

```text
pi@sentinel:~/bench $ ./crossing test
  FAIL  nobody presses: the round takes its full time
  ok    a round ends with red alone
  ok    a press during green cuts it short
  FAIL  but the first part of green runs in full
  FAIL  a press during red does not cut the next green
  FAIL  nor does one at the last moment of red
```

Take this one away too.

**Why.** Because the times are a parameter, the test needs milliseconds where the street needs seconds. And it measures them. `asked` alone would not notice that green is missing its first part: the answer is still right, only much too early. The test asks for **at least** 55 or 15 ms, and not for exactly that much. Linux may wake a program later, never earlier, so a slow moment of your Pi can't make the test fail.

What it doesn't check: a round that takes too long, or a finger that holds the button down. The third try in step 3 did the second one, by hand.

## What you built

- A program whose logic never mentions a pin, and runs on the board, in simulation and in a test.
- A wait with a deadline that ignores the wrong events.
- A conscious decision about old events in a queue. You will meet that question again with every network connection.

In the lab, you open the box you have been using all the time, and write `nk/gpio.hpp` yourself. It starts in the course folder:

```sh
cd ~/course/code
```
