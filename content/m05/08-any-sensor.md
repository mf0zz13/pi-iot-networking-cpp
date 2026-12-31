# Any sensor will do

**Where we are.** You can ask the TMP102 (lesson 6) and decode its answer (lesson 7). A program that does both by hand is tied to this chip, on this bus. In module 03 you put a panel between a program and its LEDs. This lesson does the same for sensors, and first settles what a sensor should hand over at all.

## A number is not a reading

Somebody gives you a note that says `23.3125`. Degrees? Celsius? Which room, and when? In a few modules this number travels to another computer, and that one can't look at your breadboard. So four things belong together:

| Field of `nk::Reading` | Example | Answers |
|---|---|---|
| `metric` | `"temperature"` | what was measured? |
| `value` | `23.3125` | how much? |
| `unit` | `"C"` | in which unit? |
| `unix_ms` | `1798115877597` | when? |

> **Key term — Unix time:** the time since the beginning of 1970, in UTC. We count it in milliseconds. It is one number, the same all over the world, without time zones and without summer time.

`nk::unix_ms_now()` returns it. The function takes the time from `system_clock`, which you know from module 02.

> **Pi 4B limit:** The Pi 4B has no clock with a battery. Right after power-up its time can be wrong, until it has asked the network. (The service is called NTP. You will see the name in a comment in `sensor.hpp`.) So the time in a reading is a claim, and not a fact. Module 16 has to deal with that.

## One socket

A lamp doesn't know whether its electricity comes from a dam or from the wind. It knows the shape of the socket. Ours has one function:

```cpp
struct Sensor {
  virtual ~Sensor() = default;
  virtual Reading read() = 0;
};
```

Three things in the library fit into it. You write their `read()` in the lab:

| Class | Where the number comes from | Metric | What it is for |
|---|---|---|---|
| `Tmp102` | two bytes from an I2C bus | `temperature` | the real sensor |
| `CpuTempSensor` | the text file from module 01 | `cpu_temperature` | no TMP102 at hand |
| `SimulatedSensor` | a calculated wave | `temperature` | tests, and work without a Pi |

The processor has a metric name of its own, on purpose. Otherwise somebody finds "temperature: 52" in a table one day, and calls the fire brigade.

## What is behind each one

**`Tmp102`** does lessons 6 and 7. It doesn't open the bus itself, because several chips can share one. It *borrows* it, through a reference: `Tmp102(I2cBus& bus, …)`. As always when something is borrowed, the owner has to live longer (module 02).

`I2cBus` is a panel too, with two functions, `read_register` and `write_register`. Behind it stands either `LinuxI2cBus`, which talks to the wires, or `FakeI2cBus`, the cabinet from lesson 5 with room for several chips.

**`CpuTempSensor`** opens `/sys/class/thermal/thermal_zone0/temp` and reads text such as `48312`. That is in thousandths of a degree. It opens the file again for every reading, because the kernel writes the text at the moment when somebody reads it.

**`SimulatedSensor`** should move like a real temperature, and still give the same numbers in every run, so that a test knows what to expect. Random numbers can't do that. A **sine wave** can: it swings up and down around a middle value, for ever and always in the same way. `std::sin`, from `<cmath>`, takes an angle and returns a value from −1 to 1. The angle is counted in *radians*: a full round is 2π, and not 360. The number π is `std::numbers::pi`, from `<numbers>`. We cut one round into 60 readings:

```text
 step       0      15     30     45     60
 angle      0     pi/2    pi   3pi/2   2pi
 sine       0      1      0     -1      0
 value    base   base+   base  base-   base
                 swing         swing
```

After step 59 comes step 0 again.

## See it in C++

`demos/any_sensor.cpp` has one function that shows a reading, and gives it four different sensors:

```cpp
// One function, four sensors. It never learns where a number comes from.
#include <exception>
#include <iostream>

#include "nk/i2c.hpp"
#include "nk/sensor.hpp"

// Knows nothing about I2C, files or waves. It only knows that a sensor can be read.
void show(nk::Sensor& sensor) {
  const nk::Reading r = sensor.read();
  std::cout << r.metric << " = " << r.value << " " << r.unit << "   at " << r.unix_ms << "\n";
}

// A sensor of our own, for the day when you want to see minus 40 on your desk.
class FixedSensor : public nk::Sensor {
 public:
  explicit FixedSensor(double value) : value_(value) {}
  nk::Reading read() override { return {"temperature", value_, "C", nk::unix_ms_now()}; }

 private:
  double value_;
};

int main() {
  try {
    nk::FakeI2cBus bus;                            // a table in memory instead of two wires
    bus.set_register(0x48, 0x00, {0xF6, 0x00});    // the bytes that a cold sensor sends
    nk::Tmp102 cold(bus);
    show(cold);

    FixedSensor fixed(-40);
    show(fixed);

    nk::SimulatedSensor wave;
    for (int i = 0; i < 3; ++i) show(wave);

    nk::CpuTempSensor processor;                   // the text file from module 01
    show(processor);
  } catch (const std::exception& problem) {
    std::cerr << "any_sensor: " << problem.what() << "\n";
    return 1;
  }
}
```

- `show(nk::Sensor& sensor)` is finished. It works with sensors that nobody has built yet.
- `bus.set_register(0x48, 0x00, {0xF6, 0x00})` puts the bytes of a freezing chip into the pretend cabinet. `nk::Tmp102` is the real class, with the real decoding. Only the wires are missing.
- `FixedSensor` is a sensor of our own, in a few lines. If you want to know what a program does at −40 °C, write one.
- The `catch` in `main` is for the last sensor: a computer without this file has no temperature to give.

## Run it

On a Pi 4B, with nothing connected:

```text
pi@sentinel:~/course/code $ ./build/m05/any_sensor
temperature = -10 C   at 1798618158266
temperature = -40 C   at 1798618158266
temperature = 21 C   at 1798618158266
temperature = 21.2091 C   at 1798618158266
temperature = 21.4158 C   at 1798618158266
cpu_temperature = 31.641 C   at 1798618158266
```

A freezer, a wave and a real processor, through one function. The last line is a measurement. Yours will be another one.

> **Common mistake:** Catching the error inside `read()` and returning 0. It looks kind: the program goes on. But 0 °C is a temperature, and from then on your log shows a frost that never was. If a sensor can't read, `read()` throws, and somebody further up decides.

> **Coming from C#:** `Sensor` is your `interface ISensor`. A `Reading` would be a `record struct`: plain values that belong together, copied when you pass them on. In C++ a plain `struct` does that by itself.

> **On the bench:** Give the processor some work, and see its number change. Run `./build/m05/any_sensor`. Then run `timeout 20 sh -c 'cat /dev/zero > /dev/null'`: it copies zeros into nothing, and `timeout` stops it after 20 seconds. Run `any_sensor` again at once. Compare the last lines: the processor has become warmer. In the other lines only the time has changed, because every reading carries its own.

## Check yourself

1. Why does `SimulatedSensor` use a wave and not random numbers?

<details><summary>Answer</summary>A test has to know the right answer in advance. The wave moves, and it is the same in every run.</details>

2. `nk::SimulatedSensor sensor(20.0, 5.0);` has the middle value 20 and the swing 5. What does the 16th call of `read()` return?

<details><summary>Answer</summary>25. The first call is step 0, so the 16th is step 15, a quarter of the round. The sine is 1 there: 20 + 5.</details>

3. `Tmp102` borrows its bus. What goes wrong if a function creates a `LinuxI2cBus` and a `Tmp102` in it, and returns only the sensor?

<details><summary>Answer</summary>The bus is destroyed at the closing brace, and the sensor's reference leads to nothing. The next <code>read()</code> is undefined behaviour. The bus has to live at least as long as the sensor.</details>

## Recap

- A `Reading` says what, how much, in which unit, and when.
- `Sensor` hides where the number comes from. Whoever wants a temperature takes a `Sensor&`.
- A sensor that can't read throws. It never invents a number.

Three sensors fit into the socket. Something has to decide which one goes in, and put it together with the LEDs and the button.
