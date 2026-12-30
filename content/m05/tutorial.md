# Tutorial: a thermometer made of three LEDs

A device in a cupboard has no screen, and nobody watches its terminal. In this tutorial you build `led_thermometer`. It shows on the breadboard how far the temperature has risen since you started it:

| LED | Level | Rise above the reference |
|---|---|---|
| green | 0 | less than half a degree |
| yellow | 1 | half a degree or more |
| red | 2 | one degree or more |

Why a *rise*, and not a temperature? Lesson 10 gave the reason: the sensor may be half a degree off or more, but it is good at noticing changes. A rise also works with every sensor. Without a TMP102, the same program shows how the Pi's processor warms up.

You need the breadboard from lesson 3. There is nothing new to wire, and no `sudo`: your user is in the groups `gpio` and `i2c`.

> **Safety:** Compare before you start: red on GPIO17 (pin 11), yellow on GPIO27 (pin 13), green on GPIO22 (pin 15), each behind its 330 Ω resistor, button on GPIO23 (pin 16), ground rail on pin 14. The sensor on pins 1, 3, 5 and 9, and nothing on 2 and 4. If you have to move a wire, `sudo poweroff` and unplug first.

**No breadboard at hand?** Put `NK_SIM=1` in front of the program, as in `NK_SIM=1 ./led_thermometer 5`. The LEDs then become lines such as `[red] ON`, and the sensor is the slow wave from lesson 8. Do the same on any computer that is not this Pi. The outputs below were made that way, so you can compare them exactly.

Work in your own file:

```text
pi@sentinel:~ $ mkdir -p ~/bench
pi@sentinel:~ $ cd ~/bench
pi@sentinel:~/bench $ nano led_thermometer.cpp
```

After **every** change, save and compile again with this command. It should print nothing:

```sh
g++ -std=c++20 -Wall -Wextra -Wpedantic -g -I ~/course/code/netkit/include led_thermometer.cpp -o led_thermometer
```

If the program behaves as before your change, you left this out. The finished version is `~/course/code/m05-i2c-sensor/tutorial/led_thermometer.cpp`, in case you get lost.

You use the library's finished headers here. Two of them, `i2c.hpp` and `sensor.hpp`, you write yourself in the lab. Today you stand on the other side of the panel.

## Step 1: One reading per second

**Goal.** Open the bench, and see what the sensor says.

```cpp
#include <charconv>
#include <chrono>
#include <exception>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <thread>

#include "nk/bench.hpp"

using namespace std::chrono_literals;

int parse_seconds(std::string_view text) {
  int seconds = 0;
  const char* const end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, seconds);
  if (result.ec != std::errc{} || result.ptr != end || seconds < 1) {
    throw std::invalid_argument("give the number of seconds, such as 30");
  }
  return seconds;
}

int run(int seconds) {
  nk::Bench bench = nk::open_bench();

  const nk::Reading first = bench.temperature->read();
  std::cout << "watching " << first.metric << " in " << first.unit << std::endl;

  for (int i = 0; i < seconds; ++i) {
    std::cout << bench.temperature->read().value << std::endl;
    std::this_thread::sleep_for(1s);
  }
  return 0;
}

int main(int argc, char** argv) {
  try {
    return run(argc > 1 ? parse_seconds(argv[1]) : 30);
  } catch (const std::exception& problem) {
    std::cerr << "led_thermometer: " << problem.what() << "\n";
    return 1;
  }
}
```

`main` and `parse_seconds` stay like this until the end.

**Run it.** The number says for how many seconds.

```text
pi@sentinel:~/bench $ NK_SIM=1 ./led_thermometer 5
watching temperature in C
21.2091
21.4158
21.618
21.8135
22
```

Now without `NK_SIM=1`. Expected on the Pi: numbers near your room's temperature that hardly change, in steps of 0.0625. If it says `watching cpu_temperature`, read the line above. It names the reason, and lesson 9 has the table.

**Why.** `run` never mentions I2C. It gets a bench, and asks its sensor. `std::endl` sends each line to the screen at once, so that you can watch.

If you see "Device or resource busy", another program holds one of your pins. Stop it first.

## Step 2: A steady number, and a reference

**Goal.** Average four samples, and measure the rise from the start. Add this above `parse_seconds`:

```cpp
// The chip makes a new measurement four times a second. Asking faster returns the same number.
double average(nk::Sensor& sensor, int count) {
  double sum = 0;
  for (int i = 0; i < count; ++i) {
    std::this_thread::sleep_for(250ms);
    sum += sensor.read().value;
  }
  return sum / count;
}
```

In `run`, replace the whole `for` loop with:

```cpp
  const double reference = average(*bench.temperature, 4);
  std::cout << std::fixed << std::setprecision(2) << "reference " << reference << std::endl;

  for (int i = 0; i < seconds; ++i) {
    const double now = average(*bench.temperature, 4);   // takes one second
    std::cout << now << "  rise " << std::showpos << now - reference << std::noshowpos << std::endl;
  }
```

**Run it.**

```text
pi@sentinel:~/bench $ NK_SIM=1 ./led_thermometer 5
watching temperature in C
reference 21.51
22.25  rise +0.74
22.77  rise +1.26
22.98  rise +1.47
22.85  rise +1.34
22.40  rise +0.89
```

**Why.** Four samples, 250 ms apart, take one second. So the averaging sets the pace of the loop, and you need no other pause. `std::fixed` with `std::setprecision(2)` gives every number two decimal places. `std::showpos` puts a plus sign in front of positive numbers, so that a rise and a fall are easy to tell apart. `std::noshowpos` switches that off again.

On the real sensor the rise stays within a few hundredths, as long as nobody touches the board. That is the resolution at work.

## Step 3: Light the LEDs

**Goal.** Turn the rise into one of three LEDs, and leave the board dark at the end. Add this below `average`:

```cpp
int simple_level(double rise) {
  if (rise >= 1.0) return 2;
  if (rise >= 0.5) return 1;
  return 0;
}

void show(nk::Bench& bench, int level) {
  bench.green->set(level == 0);
  bench.yellow->set(level == 1);
  bench.red->set(level == 2);
}

// Leaves the breadboard dark when the program ends, also after an exception.
class DarkAtTheEnd {
 public:
  explicit DarkAtTheEnd(nk::Bench& bench) : bench_(bench) {}
  ~DarkAtTheEnd() {
    try {
      show(bench_, -1);   // no LED has this level
    } catch (const std::exception&) {
      // a destructor must not throw
    }
  }
  DarkAtTheEnd(const DarkAtTheEnd&) = delete;
  DarkAtTheEnd& operator=(const DarkAtTheEnd&) = delete;

 private:
  nk::Bench& bench_;
};
```

In `run`, add the guard directly below the line that opens the bench:

```cpp
  const DarkAtTheEnd guard(bench);
```

And replace the output line inside the loop with:

```cpp
    const int level = simple_level(now - reference);
    show(bench, level);
    std::cout << now << "  rise " << std::showpos << now - reference << std::noshowpos << "  level "
              << level << std::endl;
```

**Run it.**

```text
pi@sentinel:~/bench $ NK_SIM=1 ./led_thermometer 6
watching temperature in C
reference 21.51
[yellow] ON
22.25  rise +0.74  level 1
[yellow] off
[red] ON
22.77  rise +1.26  level 2
22.98  rise +1.47  level 2
22.85  rise +1.34  level 2
[yellow] ON
[red] off
22.40  rise +0.89  level 1
[green] ON
[yellow] off
21.71  rise +0.20  level 0
[green] off
```

**Why.** `show` sets all three pins every time. That is simpler than remembering which one was lit, and no old light can stay on by accident.

The guard is the owner from module 02 at work. It is declared after the bench, so it is destroyed *before* the bench, while the pins are still ours. Suppose the sensor stops answering in the middle: `read()` throws, the stack unwinds, the LEDs go dark, and only then `main` prints the error. We tried that with a pretend bus whose chip disappears after three seconds:

```text
watching temperature in C
reference 23.00
24.00  rise +1.00  level 2
led_thermometer: I2C device 0x48: No such device or address
```

The red LED went off with it. (If you stop the program with Ctrl-C, no destructor runs, and an LED may stay lit. `gpioset -c gpiochip0 -t 0 17=0 27=0 22=0` helps.)

> **Pi 4B limit:** Only one LED is lit at any time, so the display takes about 4 mA. The Pi could drive all three. But a device that runs day and night shouldn't use more light than its message needs.

## Step 4: Stop the flicker

**Goal.** Give the display a memory.

Suppose the rise hovers around half a degree: 0.44, 0.50, 0.44, 0.50. That is one step of the sensor, to and fro. `simple_level` jumps between 0 and 1 every second. The LEDs flicker, although nothing in the room changes.

The cure is in every heating thermostat. Switch **up** at one value, and **down** at a lower one. Between the two, keep what you have.

> **Key term — hysteresis:** the answer depends on where you come from. Going up and going down have different limits.

```text
 rise     0.35      0.50
 ----------|---------|---------->
  level 0  |  keep   |  level 1
           |  what   |
           |  it was |
```

You can't order such a temperature from your room, so test the rule with a list. Make a second file, `~/bench/levels.cpp`:

```cpp
// levels: the same rises in temperature, judged with and without a memory. No hardware needed.
#include <iomanip>
#include <iostream>

int simple_level(double rise) {
  if (rise >= 1.0) return 2;
  if (rise >= 0.5) return 1;
  return 0;
}

// 0 = near the reference, 1 = warmer, 2 = much warmer.
// Going up needs the full step. Going down needs a bit extra, so the LEDs don't flicker.
int next_level(int level, double rise) {
  constexpr double step = 0.5;
  constexpr double extra = 0.15;
  while (level < 2 && rise >= (level + 1) * step) ++level;
  while (level > 0 && rise < level * step - extra) --level;
  return level;
}

int main() {
  int level = 0;
  std::cout << "rise   simple  with memory\n";
  for (const double rise : {0.44, 0.50, 0.44, 0.50, 0.44, 0.31, 1.06, 0.94, 1.00, 0.81}) {
    level = next_level(level, rise);
    std::cout << std::fixed << std::setprecision(2) << rise << "   " << simple_level(rise) << "       "
              << level << "\n";
  }
}
```

**Run it.** It uses no header of the library, and no hardware:

```text
pi@sentinel:~/bench $ g++ -std=c++20 -Wall -Wextra levels.cpp -o levels
pi@sentinel:~/bench $ ./levels
rise   simple  with memory
0.44   0       0
0.50   1       1
0.44   0       1
0.50   1       1
0.44   0       1
0.31   0       0
1.06   2       2
0.94   1       2
1.00   2       2
0.81   1       1
```

In the first five lines, the column in the middle changes four times. The right one goes up once, and stays until the rise has clearly dropped, to 0.31.

```visual
file: two-limits.html
caption: Go to and fro between 0.44 and 0.50, and compare the two numbers of changes.
text: You move the rise along a scale from 0 to 1.5, in steps of 0.0625, the step of the sensor. Below, two displays judge the same rise, each with a green, a yellow and a red LED, its level, and the number of times it has changed. The left one is `simple_level`, with one limit for each level: 0.50 and 1.00. The right one is `next_level`. It goes up at the same limits, and down only below 0.35 and 0.85.
  At the start the rise is 0.44, and both show level 0, green.
  One step up, to 0.50: both change to level 1, yellow. One step down, to 0.44: the left one goes back to level 0. The right one stays at level 1, because 0.44 is not below 0.35. Every further step to and fro changes the left one again, and the right one no more.
  Only at 0.31 does the right one go back to level 0. It is the same between yellow and red: at 1.00 both change to level 2, at 0.94 the left one drops to level 1 and the right one stays, and at 0.81 the right one goes down as well.
  Between the two limits the right display keeps what it had.
```

**Why.** `next_level` gets the old level, and returns the new one. The first `while` climbs as long as the next limit is reached. The second goes down only if the rise is below the limit *minus* 0.15. It is a `while` and not an `if`, so that a jump of two levels works at once. The gap of 0.15 is more than two steps of the sensor, so one flipping step can't cross it.

Now use it. In `led_thermometer.cpp`, replace the function `simple_level` with `next_level`, together with its comment. In `run`, add a variable above the loop, because the level has to survive from one round to the next:

```cpp
  int level = 0;
```

And change the line in the loop that calls `simple_level`:

```cpp
    level = next_level(level, now - reference);
```

Run it for 6 seconds with `NK_SIM=1` again. In the line with a rise of `+0.89`, the level is now 2, and red stays on.

## Step 5: A new reference at the press of a button

**Goal.** Say with the button: "from here on, this is normal". Add this above `parse_seconds`:

```cpp
bool button_was_pressed(nk::InputPin& button) {
  bool pressed = false;
  while (const auto event = button.read_event()) pressed = pressed || event->pressed;
  return pressed;
}
```

In `run`, take the `const` away from `reference`. Then add this directly below the line that computes `now`:

```cpp
    if (button_was_pressed(*bench.button)) {
      reference = now;
      std::cout << "new reference " << reference << std::endl;
    }
```

**Run it** on the Pi for a minute, warm the sensor with a finger until red is lit, and press the button once. Expected on the Pi, with your own numbers:

```text
24.59  rise +1.27  level 2
new reference 24.59
24.59  rise +0.00  level 0
```

**Why.** The program spends nearly all its time asleep, inside `average`. If it only asked "is the button down *now*?", it would miss most presses. But the kernel takes a note of each edge, and keeps it until you read it (module 03, lesson 6). `read_event` never waits, so the loop collects everything that happened during the last second. The answer may come up to a second late, and a press isn't lost.

The simulated button can't be pressed from the keyboard. This step belongs to the breadboard.

## Step 6: Take it for a walk

**Goal.** Watch a real temperature move.

```text
pi@sentinel:~/bench $ ./led_thermometer 120
```

**With the TMP102:** wait for green. Then touch the top of the small black chip with a dry finger, or breathe on it. Don't touch the pins. Expected on the Pi: yellow, and then red. Take the finger away, and time how long it takes to get back to green. Cooling is slower than warming.

**With the processor's temperature:** open a second SSH window, and give one core some work for 30 seconds:

```text
pi@sentinel:~ $ timeout 30 sh -c 'cat /dev/zero > /dev/null'
```

Red should come on while the work runs, and go off after it. This sensor is rough, and jumps by a degree or two even when nothing happens (lesson 10). So yellow or red may show up without any work. The gap of 0.15 was made for the TMP102. What would you change for this one?

## What you built

A sensor, a decision and a display: that is a complete small device, except that it tells nobody. Look at what the program does **not** contain: no address `0x48`, no register, no shift, no pin number. All of that sits behind `open_bench()` and `read()`.

In the lab you write what sits there. It starts in the course folder:

```sh
cd ~/course/code
```
