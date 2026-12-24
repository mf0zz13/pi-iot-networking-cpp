# Any sensor will do: one interface, three sensors, one bench

**Where we are.** You can read registers (lesson 3) and decode two bytes (lesson 4). In module 03 you hid real and pretend LEDs behind one interface, `OutputPin`. This lesson does the same for sensors, puts the whole breadboard into one object called `Bench`, and asks what you gain from taking more than one sample.

## The socket in the wall

A lamp doesn't know whether its electricity comes from a dam or a wind turbine. It knows the shape of the socket. If the shape fits, it works.

Our socket for sensors has one function:

```cpp
struct Sensor {
  virtual ~Sensor() = default;
  virtual Reading read() = 0;
};
```

Three things can be plugged in:

| Class | Where the number comes from | Metric | What it is for |
|---|---|---|---|
| `Tmp102` | two bytes over I2C | `temperature` | the real sensor |
| `CpuTempSensor` | the text file from module 01 | `cpu_temperature` | you have no TMP102, or it failed |
| `SimulatedSensor` | a sine wave | `temperature` | tests, and work without a Pi |

## A number is not a reading

`23.3125` alone is worth little. Degrees of what? Celsius? Measured when? In a few modules this number will travel to another computer, and that computer can't look at your breadboard. So `read()` returns four things that belong together:

| Field of `Reading` | Example | Answers |
|---|---|---|
| `metric` | `"temperature"` | what was measured? |
| `value` | `23.3125` | how much? |
| `unit` | `"C"` | in which unit? |
| `unix_ms` | `1798115877597` | when? |

> **Key term — Unix time:** the time since the start of 1970, in UTC. We count it in milliseconds. It is one number, the same all over the world, with no time zones and no summer time.

The processor's temperature has its own metric name on purpose. Otherwise somebody would find "temperature: 52" in a table and call the fire brigade.

> **Pi 4B limit:** The Pi 4B has no battery-backed clock. Straight after power-up `unix_ms` can be wrong, until the Pi has asked the network for the time. (The service it asks is called NTP, the Network Time Protocol. You will see the name in a comment in `sensor.hpp`.) The reading is still good, but its date is not. A later module deals with this. For now, remember that the time in a reading is a claim, not a fact.

## Where each sensor gets its number

**`Tmp102`** holds a *reference* to the bus, `I2cBus& bus_`. It borrows the bus and doesn't own it, because several chips can share one. As always with borrowing, the owner must live longer. `I2cBus` is an interface too, with two implementations: `LinuxI2cBus` talks to the wires, and `FakeI2cBus` is the table from lesson 4, extended to several addresses.

**`CpuTempSensor`** opens `/sys/class/thermal/thermal_zone0/temp`, reads text such as `48312`, and divides by 1000. You did this in module 01. It opens the file again for every reading, because the kernel produces the text at the moment you read it.

**`SimulatedSensor`** should move like a real temperature, but be the same in every run, so that a test knows what to expect. A sine wave does that. `std::sin`, from `<cmath>`, takes an angle and returns a value between −1 and 1. The angle is in *radians*: a full round is 2π, not 360. The constant π is `std::numbers::pi`, from `<numbers>`. We cut one round into 60 readings:

```text
 reading    0     15     30     45     60
 angle      0    pi/2    pi   3pi/2   2pi
 sine       0      1      0     -1      0
 value    base  base+   base  base-   base
                swing         swing
```

## The bench

Now all parts come together. `nk/bench.hpp` is given to you complete:

```cpp
struct Bench {
  std::unique_ptr<OutputPin> red, yellow, green;
  std::unique_ptr<InputPin> button;
  std::unique_ptr<I2cBus> bus;           // never null
  std::unique_ptr<Sensor> temperature;   // may use *bus, so it is declared (and destroyed) in this order
  bool simulated;
};
```

`open_bench()` fills it. This is what it decides:

```text
 NK_SIM=1, or no /dev/gpiochip0 ?
   yes -> pretend LEDs, button, bus and sensor
   no  -> real LEDs and button, then:
          does a TMP102 answer at 0x48 ?
            yes -> Tmp102
            no  -> message, then CpuTempSensor
```

To find out whether the sensor answers, it reads it once. If that throws a `std::system_error`, it prints the reason and takes the processor's temperature instead. So the message tells you which side of lesson 2 to look at:

| Message | Meaning |
|---|---|
| `No TMP102 (open /dev/i2c-1: No such file or directory): using the CPU temperature instead` | I2C is switched off |
| `No TMP102 (I2C device 72: No such device or address): using the CPU temperature instead` | nobody answered. 72 is `0x48` in decimal |

In the first case there is no bus to put into `bench.bus`. The pointer still isn't null: it gets a `FakeI2cBus` without a single chip. Whoever asks it for a register gets the same exception as on a real bus where nobody answers.

The order of the members matters. C++ destroys them from the last to the first, so the sensor goes before the bus that it borrows.

> **Common mistake:** Checking `bench.simulated` to find out which sensor you have. On a real Pi without a TMP102, `simulated` is `false`, and the sensor is still not the TMP102. The `metric` of a reading tells you.

## Many samples, one answer

If the true temperature lies between two steps, the chip flips between them. The average of several samples comes closer to the truth than any single one, and it is steadier. That is **averaging**, and it has two limits.

First, it needs *new* values. The TMP102 measures four times per second. Ask a hundred times in a row and you get the same number a hundred times, and its average is no better. So we wait 250 ms between samples.

Second, it can't repair a wrong value. One wild number spoils the whole average. The demo shows both cases.

## See it in C++

```cpp
// Lesson 5 — one function that works with every sensor, and what an average can and cannot do.
#include <chrono>
#include <exception>
#include <iomanip>
#include <iostream>
#include <thread>
#include <utility>
#include <vector>

#include "nk/bench.hpp"

struct Summary {
  double lowest, highest, average;
};

// Knows nothing about I2C, files or waves. It only knows that a sensor can be read.
Summary take(nk::Sensor& sensor, int count, std::chrono::milliseconds pause) {
  double sum = 0, lowest = 0, highest = 0;
  for (int i = 0; i < count; ++i) {
    if (i > 0) std::this_thread::sleep_for(pause);
    const double value = sensor.read().value;
    if (i == 0 || value < lowest) lowest = value;
    if (i == 0 || value > highest) highest = value;
    sum += value;
  }
  return {lowest, highest, sum / count};
}

// Plays back a list. With this you decide what the "room" does.
class ScriptedSensor : public nk::Sensor {
 public:
  explicit ScriptedSensor(std::vector<double> values) : values_(std::move(values)) {}
  nk::Reading read() override {
    const double value = values_[next_];
    next_ = (next_ + 1) % values_.size();
    return {"temperature", value, "C", nk::unix_ms_now()};
  }

 private:
  std::vector<double> values_;
  std::size_t next_ = 0;
};

void report(const char* label, const Summary& s) {
  std::cout << std::left << std::setw(16) << label << std::right << std::fixed << std::setprecision(3)
            << "low " << s.lowest << "   high " << s.highest << "   average " << s.average << "\n";
}

int main() {
  using namespace std::chrono_literals;
  try {
    ScriptedSensor flicker({21.0, 21.0625, 21.0, 21.0625, 21.0625, 21.0, 21.0625, 21.0});
    ScriptedSensor one_bad({21.0, 21.0, 21.0, 21.0, 85.0, 21.0, 21.0, 21.0});
    report("last step flips", take(flicker, 8, 0ms));
    report("one wild value", take(one_bad, 8, 0ms));

    nk::Bench bench = nk::open_bench();
    const nk::Reading now = bench.temperature->read();
    std::cout << "\nthis bench: " << (bench.simulated ? "simulated" : "real") << ", metric "
              << now.metric << ", unit " << now.unit << ", unix_ms " << now.unix_ms << "\n";
    report(now.metric.c_str(), take(*bench.temperature, 8, 250ms));
  } catch (const std::exception& problem) {
    std::cerr << "error: " << problem.what() << "\n";
    return 1;
  }
}
```

- **`Summary take(nk::Sensor& sensor, …)`** takes any sensor by reference. This function is finished, for sensors that nobody has built yet.
- **`ScriptedSensor : public nk::Sensor`** is a fourth thing for the socket, written in ten lines. When you want to know what your code does with a strange value, script it.
- **`nk::Bench bench = nk::open_bench();`** is the only line about hardware.
- **`*bench.temperature`** turns the `unique_ptr` into the reference that `take` wants. `take` borrows, and the bench stays the owner.

## Run it

With `NK_SIM=1`, on any Linux machine:

```text
pi@sentinel:~/course/code $ NK_SIM=1 ./build/m05/sample
last step flips low 21.000   high 21.062   average 21.031
one wild value  low 21.000   high 85.000   average 29.000

this bench: simulated, metric temperature, unit C, unix_ms 1798115877597
temperature     low 21.209   high 22.486   average 21.882
```

The first line shows averaging at its best: 21.031 lies between the two steps, and the chip can't say that by itself. The second shows its weakness. Seven good values and a single 85 give 29.0, a number that nobody ever measured. The low and high values beside it give the game away, so print them while you are getting to know a sensor.

Run it without `NK_SIM=1` on the Pi. The first two lines stay the same, because they are scripted. The rest is your room.

> **On the bench:** Run `./build/m05/sample` with the TMP102, then once more while you breathe on the sensor. Watch how far apart low and high are. With no TMP102 you see the message, the metric `cpu_temperature`, and a larger spread, since the processor warms up and cools down within seconds.

## Check yourself

1. Your program prints `cpu_temperature`, but the TMP102 is on the breadboard. Where do you look first?

<details><summary>Answer</summary>At the message that <code>open_bench()</code> printed. "open /dev/i2c-1" points to the Pi's settings, and "I2C device 72" points to the wires. Then use <code>bus_check</code> and <code>i2cdetect</code> from lesson 2.</details>

2. Why does <code>SimulatedSensor</code> use a wave and not random numbers?

<details><summary>Answer</summary>A test must know the right answer in advance. The wave moves, and it is the same in every run.</details>

3. Is the average of 100 samples taken within 10 ms better than one sample?

<details><summary>Answer</summary>Not with a TMP102. It makes four measurements per second, so nearly all 100 samples are the same measurement.</details>

## Recap

- `Sensor` hides where a number comes from, and `Reading` says what, how much, in which unit and when.
- `open_bench()` gives you the real breadboard, falls back to the processor's temperature, or simulates everything.
- Averages smooth small flicker. They need fresh samples, and they don't repair wrong ones.

In the tutorial, the three LEDs become a thermometer that you can read from across the room.
