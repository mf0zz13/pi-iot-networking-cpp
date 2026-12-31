# One bench for every program

**Where we are.** You have interfaces for LEDs, for the button, for the bus and for sensors, and real and pretend classes behind each of them. Every program from here to the end of the course needs all of it: three LEDs, one button, one sensor. If each of them opened its parts by itself, the numbers 17, 27, 22, 23 and `0x48` would stand in twenty programs. This lesson puts them into one place.

## The light switch at the door

When you come into a workshop, you flip one switch, and the lamps, the sockets and the fan have power. You don't walk to every machine. If the fan is broken, the lamps go on all the same, and a note on the wall says what is missing.

That switch is a function, `nk::open_bench()`. It returns one object that holds the whole breadboard:

```cpp
struct Bench {
  std::unique_ptr<OutputPin> red, yellow, green;
  std::unique_ptr<InputPin> button;
  std::unique_ptr<I2cBus> bus;           // never null
  std::unique_ptr<Sensor> temperature;   // may use *bus. Destroyed before it: the last member goes first
  bool simulated;
};
```

Each member is a pointer to a panel. The program that uses the bench can't tell what stands behind it, and doesn't need to.

**The order of the last two pointers matters.** The sensor borrows the bus, so it has to go first. C++ destroys members from the last to the first: first `temperature`, then `bus`. If you exchange these two lines, the sensor outlives its bus.

## What `open_bench()` decides

```text
 NK_SIM=1, or no /dev/gpiochip0 ?
   yes --> pretend LEDs, button, bus and sensor
   no  --> real LEDs and button, and then:
           does a TMP102 answer at 0x48 ?
             yes --> Tmp102
             no  --> says why, and takes CpuTempSensor
```

How does it find out whether the sensor answers? It reads it once. If that throws a `std::system_error`, it prints the reason and takes the processor's temperature. So the course never stops for a missing part. The message tells you which side of lesson 4 to look at:

| In the brackets after `No TMP102` | Side |
|---|---|
| `open /dev/i2c-1: No such file or directory` | the Pi's: I2C is switched off |
| `open /dev/i2c-1: Permission denied` | the Pi's: your user isn't in the group `i2c` |
| `I2C device 0x48: No such device or address` | the chip's: nobody answered |
| `I2C device 0x48:` with `Connection timed out` or `Input/output error` | the chip's: the bus is disturbed. Is a wire held down? |

In the first two cases there is no bus to put into `bench.bus`. The pointer still isn't null. It gets a `FakeI2cBus` without a single chip. Whoever asks it gets "nobody answers", exactly as on a real bus with empty wires. So no program has to test whether there is a bus.

## See it in C++

`demos/which_bench.cpp` flips the switch and says what it found:

```cpp
// Opens the bench and says what is really there: real or pretend parts, and which sensor.
#include <exception>
#include <iostream>
#include <system_error>

#include "nk/bench.hpp"

int main() {
  try {
    nk::Bench bench = nk::open_bench();
    std::cout << "LEDs and button: " << (bench.simulated ? "pretend" : "real") << "\n";

    const nk::Reading now = bench.temperature->read();
    std::cout << "sensor:          " << now.metric << ", " << now.value << " " << now.unit << "\n";

    std::cout << "0x48 on the bus: ";
    try {
      bench.bus->read_register(0x48, 0x00, 2);
      std::cout << "answers\n";
    } catch (const std::system_error& problem) {
      std::cout << problem.what() << "\n";
    }
  } catch (const std::exception& problem) {
    std::cerr << "which_bench: " << problem.what() << "\n";
    return 1;
  }
}
```

- `nk::open_bench()` is the only line that has anything to do with hardware.
- `bench.temperature->read()` is the same line for every bench. What comes out is not the same: metric and value depend on the sensor behind it. And a sensor that falls silent later on makes this line throw.
- The inner `try` asks the bus for address `0x48` directly. If there is no chip, that is an exception, and here it is an ordinary answer to our question.

## Run it

With `NK_SIM=1`, on any Linux computer:

```text
pi@sentinel:~/course/code $ NK_SIM=1 ./build/m05/which_bench
LEDs and button: pretend
sensor:          temperature, 21 C
0x48 on the bus: answers
```

The chip that answers here is poorer than the pretend chip from lesson 5. That one had all four registers. `open_bench()` fills only register 0 of its own, with `15 00`, which is 21 °C. The other three were never set, so they give `ff ff`, by our rule from lesson 5. So you can't rehearse the look at the configuration here: the `60 a0` never appears on this bench.

Without `NK_SIM=1`, on the real Pi. **From here on, `open_bench()` takes your real pins**, so run it without `NK_SIM=1` only on the Pi with this breadboard. Expected on the Pi with the TMP102:

```text
pi@sentinel:~/course/code $ ./build/m05/which_bench
LEDs and button: real
sensor:          temperature, 23.3125 C
0x48 on the bus: answers
```

Expected on the Pi with I2C switched on and no sensor:

```text
pi@sentinel:~/course/code $ ./build/m05/which_bench
No TMP102 (I2C device 0x48: No such device or address): using the CPU temperature instead
LEDs and button: real
sensor:          cpu_temperature, 32.128 C
0x48 on the bus: I2C device 0x48: No such device or address
```

LEDs and button are real in both cases. Only the sensor is another one. The metric says so, and so does the unusual warmth.

> **Common mistake:** Asking `bench.simulated` to find out which sensor you have. On a real Pi without a TMP102, `simulated` is `false`, and the sensor is still not a TMP102. Look at the `metric` of a reading.

If you get "Device or resource busy", another program holds one of your pins. That may be a forgotten one in a second terminal. A pin has one owner (module 03), and with `open_bench()` a program takes all four.

> **Pi 4B limit:** There is one breadboard, so only one program at a time can have the bench. That is why the finished device in module 22 is a single program with one `open_bench()`, and not five small ones.

> **On the bench:** Run `./build/m05/which_bench` without `NK_SIM=1`. Then run it a second time while `gpioset -c gpiochip0 27=1` holds the yellow LED in another terminal, and read the message. Afterwards stop `gpioset` with Ctrl-C, and switch the LED off with `gpioset -c gpiochip0 -t 0 27=0`.

## Check yourself

1. A program prints `cpu_temperature`, although the TMP102 is on the breadboard. Where do you look first?

<details><summary>Answer</summary>At the line that begins with <code>No TMP102</code>. It names the side: <code>open /dev/i2c-1</code> is the Pi's, <code>I2C device 0x48</code> is the chip's. Then go on with lesson 4.</details>

2. I2C is switched off. What happens if a program calls `bench.bus->read_register(0x48, 0x00, 2)`?

<details><summary>Answer</summary>It throws a <code>std::system_error</code>, "No such device or address". <code>bench.bus</code> is a <code>FakeI2cBus</code> without a chip. It isn't null, so nothing crashes.</details>

3. Why does `open_bench()` print the reason, and not only switch over silently?

<details><summary>Answer</summary>Otherwise you would work with the processor's temperature for a week and believe that it is your room. A program that replaces something has to say so.</details>

## Recap

- `open_bench()` is the only place that knows pins, address and `NK_SIM`.
- If the TMP102 doesn't answer, it says why, and uses the processor's temperature.
- `bench.bus` is never null, and the sensor is destroyed before the bus that it borrows.

Now a number comes out on every machine. One question is left: how much do you believe it?
