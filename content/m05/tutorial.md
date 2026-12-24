# Tutorial: an LED thermometer

The Pi has no screen, and a device in a cupboard has nobody watching a terminal. In this tutorial you build `led_thermometer`, which shows on the breadboard how far the temperature has risen since you started it:

| LED | Level | Rise above the reference |
|---|---|---|
| green | 0 | less than half a degree |
| yellow | 1 | half a degree or more |
| red | 2 | one degree or more |

Why a *rise* and not a temperature? Lesson 4 gave the reason: the sensor may be half a degree off or more, but it is good at noticing changes. A rise also works with every sensor. If you have no TMP102, the same program shows how the Pi's processor warms up.

You need the breadboard from lesson 2 and about 40 minutes. No `sudo`: your user is in the groups `gpio` and `i2c`. The finished program is `m05-i2c-sensor/tutorial/led_thermometer.cpp`.

> **Safety:** There is nothing to wire. If you find a loose wire, run `sudo poweroff`, unplug the Pi, and only then push it back in.

**No breadboard at hand?** Put `NK_SIM=1` in front of the command, as in the outputs below. The LEDs become lines such as `[red] ON`, and the sensor is a slow wave.

You use the finished headers from `netkit/include` here. Two of them, `i2c.hpp` and `sensor.hpp`, are what you write yourself in the lab, in a folder of their own. Your files there don't affect this tutorial. Today you stand on the other side and *use* these headers.

## Step 1: One reading per second

**Goal.** Open the bench and see what the sensor says.

Create `~/led_thermometer.cpp`:

```cpp
#include <chrono>
#include <cstdlib>
#include <exception>
#include <iomanip>
#include <iostream>
#include <thread>

#include "nk/bench.hpp"

using namespace std::chrono_literals;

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
    return run(argc > 1 ? std::atoi(argv[1]) : 30);
  } catch (const std::exception& problem) {
    std::cerr << "error: " << problem.what() << "\n";
    return 1;
  }
}
```

**Run it.** The number is how many seconds it should run.

```text
pi@sentinel:~/course/code $ g++ -std=c++20 -Wall -Wextra -Wpedantic \
    -Inetkit/include ~/led_thermometer.cpp -o ~/led_thermometer
pi@sentinel:~/course/code $ NK_SIM=1 ~/led_thermometer 5
watching temperature in C
21.2091
21.4158
21.618
21.8135
22
```

Now without `NK_SIM=1`. Expected on the Pi: numbers near your room temperature, in steps of 0.0625, that hardly change. If you see `cpu_temperature`, read the message above it. It names the reason.

**Why.** `run` never mentions I2C. It gets a bench and asks its sensor. `std::endl` sends each line to the screen at once, so you can watch.

If you see "Device or resource busy", another program is holding one of your GPIO lines. Stop it first.

## Step 2: A steady number and a reference

**Goal.** Average four samples, and measure the rise from the start.

Add this above `run`:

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
pi@sentinel:~/course/code $ NK_SIM=1 ~/led_thermometer 5
watching temperature in C
reference 21.51
22.25  rise +0.74
22.77  rise +1.26
22.98  rise +1.47
22.85  rise +1.34
22.40  rise +0.89
```

**Why.** Four samples, 250 ms apart, take one second. So the averaging sets the pace of the loop, and you need no other pause. `std::fixed` with `std::setprecision(2)` gives every number two decimal places. `std::showpos` prints a plus sign in front of positive numbers, which makes a rise and a fall easy to tell apart, and `std::noshowpos` switches that off again. `average` takes any `Sensor`, so you could test it with a `ScriptedSensor` from lesson 5.

On the real sensor the rise now stays within a few hundredths if nobody touches the board. That is the resolution at work.

## Step 3: Light the LEDs

**Goal.** Turn the rise into one of three LEDs, and leave the board dark at the end.

Add this below `average`:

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

// Leaves the breadboard dark, whichever way the program ends.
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

In `run`, add the guard directly after the bench:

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
pi@sentinel:~/course/code $ NK_SIM=1 ~/led_thermometer 6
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

The guard is RAII from module 02. It is declared after the bench, so it is destroyed *before* the bench, while the pins are still ours. Think about a sensor that stops answering in the middle: `read()` throws, the stack unwinds, and the LEDs go dark before the error is printed. Let the program run to its end, though. Ctrl-C kills it on the spot, and then no destructor runs.

> **Pi 4B limit:** Only one LED is lit at any time, so the display draws 3 to 4 mA. The Pi could supply all three, but a device that runs day and night shouldn't use more light than its message needs.

## Step 4: Stop the flicker

**Goal.** Give the display a memory.

Suppose the rise hovers around half a degree: 0.44, 0.50, 0.44, 0.50. That is one step of the sensor, back and forth. `simple_level` jumps between 0 and 1 every second, and the LEDs flicker although nothing in the room changes.

The cure is known from every heating thermostat. Switch **up** at one value and **down** at a lower one. Between the two, keep what you have.

> **Key term — hysteresis:** the answer depends on where you come from. Going up and going down have different limits.

```text
 rise   0.35      0.50
 ---------|---------|---------->
  level 0 |  keep   |  level 1
          |  what   |
          |  it was |
```

You can't order such a temperature from your room, so test the rule with a list. Create a second file, `~/levels.cpp`:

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

**Run it.** It uses no netkit header and no hardware.

```text
pi@sentinel:~/course/code $ g++ -std=c++20 -Wall -Wextra ~/levels.cpp -o ~/levels
pi@sentinel:~/course/code $ ~/levels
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

In the first five lines, the left column changes four times. The right one goes up once and stays until the rise has clearly dropped, to 0.31.

**Why.** `next_level` gets the old level and returns the new one. The first `while` climbs as long as the next limit is reached. The second goes down only when the rise is below the limit *minus* 0.15. A `while` instead of an `if` allows a jump of two levels at once. The gap of 0.15 is more than two sensor steps, so one flipping bit can't cross it.

Now use it. Copy `next_level` with its comment into `led_thermometer.cpp`, in place of `simple_level`. In `run`, add a variable before the loop, because the level must survive from one round to the next:

```cpp
  int level = 0;
```

and change the line in the loop:

```cpp
    level = next_level(level, now - reference);
```

Run it with `NK_SIM=1` again. In the line with a rise of `+0.89`, the level is now 2 and not 1, and red stays on.

## Step 5: A new reference at the press of a button

**Goal.** Use the button to say "from here on, this is normal".

Add this above `run`:

```cpp
bool button_was_pressed(nk::InputPin& button) {
  bool pressed = false;
  while (const auto event = button.read_event()) pressed = pressed || event->pressed;
  return pressed;
}
```

In `run`, remove `const` from `reference`. Then add this directly after the line that computes `now`:

```cpp
    if (button_was_pressed(*bench.button)) {
      reference = now;
      std::cout << "new reference " << reference << std::endl;
    }
```

**Run it** on the Pi for a minute, warm the sensor until red is lit, and press the button. Expected on the Pi, with your own numbers:

```text
24.55  rise +1.24  level 2
new reference 24.61
24.61  rise +0.00  level 0
```

**Why.** The program spends nearly all its time asleep inside `average`. If it only asked "is the button down *now*?", it would miss most presses. But the kernel notes each edge and keeps it until you read it. `read_event` from module 03 never blocks, so the loop collects everything that happened during the last second. The reaction may come up to a second late, and no press is lost.

The simulated button can't be pressed from the keyboard. This step belongs to the breadboard.

## Step 6: Take it for a walk

**Goal.** Watch a real temperature move.

```text
pi@sentinel:~/course/code $ ~/led_thermometer 120
```

**With the TMP102:** wait for green. Then breathe on the breakout, or touch the top of the small black chip with a dry finger. Don't touch the pins. It passes yellow within seconds and reaches red. Take your finger away and time how long it needs to get back to green. Cooling is slower than warming.

**With the processor's temperature:** open a second SSH window and give one core some work for 30 seconds:

```text
pi@sentinel:~ $ timeout 30 sh -c 'cat /dev/zero > /dev/null'
```

Red comes on within a few seconds and goes off soon after the work ends. The processor's sensor moves in coarser steps, and you will be glad about step 4.

## What you have

A program with a sensor, a decision and a display. That is a complete small device, except that it tells nobody. Look at what it does *not* contain: no address `0x48`, no register, no shift. All of that sits behind `bench.temperature->read()`.

In the lab you write what is behind it.
