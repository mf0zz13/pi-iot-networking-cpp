# How much current? Volts, ohms and one LED

**Where we are.** In module 02 you gave every descriptor one owner, and wrote `nk::UniqueFd` for it. Until now your programs only touched files. In this module they switch real lights. A bug in a file program costs you a file, but a mistake in wiring can cost you the Pi. So we begin with the one calculation that protects it. Nothing gets wired in this lesson.

## Before you start

Log in to the Pi, fetch what has changed in the course, and build this module:

```text
pi@sentinel:~ $ git -C ~/course pull
pi@sentinel:~ $ cd ~/course/code
pi@sentinel:~/course/code $ cmake -S m03-gpio -B build/m03
pi@sentinel:~/course/code $ cmake --build build/m03 -j2
```

The build has worked if it ends with a line that starts with `[100%]`. All commands of the lessons run in `~/course/code`. A new login starts in your home folder, so after each one, type `cd ~/course/code` first.

## Water in a hose

Picture a tank of water on a shelf, with a hose leading down to the floor.

- The height of the tank decides how hard the water pushes. That is **voltage**, measured in volts (V).
- The amount of water that flows per second is **current**, measured in amperes (A). Our currents are thousandths of an ampere: milliamperes (mA).
- A narrow piece of hose slows the flow. That is **resistance**, measured in ohms (Ω).

More push gives more flow. A narrower hose gives less.

Here the picture stops helping. Water runs out of an open hose, but electricity does not run out of an open wire. Current flows only in a closed loop, from a point of higher voltage back to the point we call 0 V.

> **Key term — GND:** "ground", the common 0 V point of a circuit. Every loop on your breadboard starts at a pin of the Pi and ends at GND.

For a resistor, the three quantities are tied together by **Ohm's law**:

```text
            voltage across it (V)
current  =  ---------------------       I = U / R
             its resistance (Ω)
```

Volts divided by ohms gives amperes. Multiply by 1000 for milliamperes. That is all the electrical arithmetic this course needs.

## An LED doesn't know when to stop

An LED, a light-emitting diode, is not a resistor. Three facts matter:

1. **It has a direction.** Current passes from the long leg to the short leg. Turned round, the LED stays dark. At our 3.3 V that does no harm.
2. **It takes a nearly fixed voltage for itself.** For a red one this is about 2.0 V, and for ordinary yellow and green ones slightly more. We call it the **voltage drop**.
3. **It does not limit its own current.** Give it a little more than its drop, and the current shoots up until something is damaged.

The third fact is why there is always a resistor in line with an LED. The LED takes its 2.0 V, the resistor gets what is left, and Ohm's law tells you the current:

```text
 GPIO pin                                     GND
  3.3 V --->[ resistor 330 Ω ]--->[ LED ]---> 0 V
             gets 1.3 V            keeps 2.0 V

 current = (3.3 - 2.0) V / 330 Ω = 0.0039 A = 3.9 mA
```

It is one loop with no side road, so the same 3.9 mA goes through the pin, the resistor and the LED.

## Two limits, and both must hold

The Pi has pins that a program can switch between 0 V and 3.3 V. They are called **GPIO** pins, for general-purpose input/output. They are made for signals, not for power.

> **Pi 4B limit:** Design for at most **8 mA from one GPIO pin** and at most **50 mA from all GPIO pins together**. GPIO works at 3.3 V. A pin connected to 5 V can be destroyed, and the processor with it.

You will read "16 mA per pin" in many tutorials. That number belongs to older Pis. Each pin has a setting called **drive strength**. It says how much current the pin can deliver while its voltage still counts as a clean 3.3 V. On older processors it went up to 16 mA. The Pi 4B has a different processor, the BCM2711. Its pins are set to 4 mA by default, and the setting goes no higher than 8 mA.

Drive strength sounds like a safety limiter, and it is not one. A pin set to 4 mA does not stop at 4 mA. **Never connect an output pin straight to GND, not even to try it.** Far more current would flow than the pin was built for, and nothing in the Pi would step in. **The resistor is what protects the pin.**

> **Common mistake:** "It worked without a resistor." It may, for a while. The LED is bright, the pin is overloaded, and one day the pin does nothing any more.

## See it in C++

Before you spend parts, spend a few lines of code. `demos/led_budget.cpp` does the arithmetic for all three LEDs, once with our resistors and once with a wrong choice:

```cpp
// How much current does each LED take from its pin, and does the whole board stay in budget?
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

struct Led {
  std::string name;
  double drop_volts;  // the voltage the LED keeps for itself while it is lit
};

constexpr double pin_volts = 3.3;     // a Pi pin that is switched on
constexpr double pin_limit_ma = 8.0;  // our design limit for one pin of a Pi 4B
constexpr double all_limit_ma = 50.0; // for all GPIO pins together

// Ohm's law: I = U / R. Volts divided by ohms gives amperes, times 1000 gives milliamperes.
double current_ma(double led_drop_volts, double ohms) {
  return (pin_volts - led_drop_volts) / ohms * 1000.0;
}

int main() {
  const std::vector<Led> leds{{"red", 2.0}, {"yellow", 2.1}, {"green", 2.2}};
  std::cout << std::fixed << std::setprecision(1);
  for (const double ohms : {330.0, 100.0}) {
    std::cout << "with " << ohms << " ohm resistors\n";
    double total = 0;
    for (const Led& led : leds) {
      const double ma = current_ma(led.drop_volts, ohms);
      total += ma;
      std::cout << "  " << std::setw(6) << led.name << std::setw(6) << ma << " mA  "
                << (ma <= pin_limit_ma ? "ok" : "TOO MUCH for one pin") << "\n";
    }
    std::cout << "     all" << std::setw(6) << total << " mA  "
              << (total <= all_limit_ma ? "ok" : "TOO MUCH for the Pi") << "\n";
  }
  return 0;
}
```

- `current_ma` is the diagram above as one line. The resistor gets `pin_volts - led_drop_volts`.
- The drops are typical values. Yours may differ by a few tenths of a volt, which changes the current by less than 1 mA at 330 Ω.
- The loop tries 100 Ω as well, because "a bit brighter" is what everybody wants next.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m03/led_budget
with 330.0 ohm resistors
     red   3.9 mA  ok
  yellow   3.6 mA  ok
   green   3.3 mA  ok
     all  10.9 mA  ok
with 100.0 ohm resistors
     red  13.0 mA  TOO MUCH for one pin
  yellow  12.0 mA  TOO MUCH for one pin
   green  11.0 mA  TOO MUCH for one pin
     all  36.0 mA  ok
```

With 330 Ω we use about half of what one pin may give and less than a quarter of what all may give. That is a comfortable place to be, and an LED is easy to see at 3 or 4 mA.

Now look at the second half. With 100 Ω, the sum for all pins is still fine, and **every single pin** is over its limit. **Remember:** a good sum proves nothing about one pin. Check both.

## Read the rings

A resistor carries its value as coloured rings. Some have four rings, some have five. Three values look almost alike, and one of them is dangerous for us:

| Value | Four rings | Five rings | Red LED takes |
|---|---|---|---|
| **330 Ω** | orange, orange, **brown**, gold | orange, orange, black, **black**, brown | 3.9 mA |
| 33 Ω | orange, orange, **black**, gold | orange, orange, black, **gold**, brown | 39 mA |
| 3300 Ω | orange, orange, **red**, gold | orange, orange, black, **brown**, brown | 0.4 mA |

The last ring is the tolerance, and it may have another colour on yours. Start reading at the other end. In the circuit a resistor has no direction.

> **Safety:** Count the rings first. "Orange, orange, black" is the start of a good 330 Ω resistor with five rings, and also of a 33 Ω resistor with four. The 33 Ω one would let through about five times what a pin may give. If you are not sure about a resistor, don't use it.

You may meet LEDs labelled "pure green" with a drop of about 3 V. For those, 0.3 V is left for the resistor, and less than 1 mA flows. Such an LED is healthy but dim.

> **On the bench:** Nothing is connected yet. Sort your parts on the table, away from the Pi: three LEDs, and three resistors that you have checked, ring by ring, against the table. Hold up each LED and find its long leg.

## Check yourself

1. On paper: which current would flow through the red LED with 470 Ω, and is it inside the limit?

<details><summary>Answer</summary>(3.3 − 2.0) V / 470 Ω = 0.0028 A, about 2.8 mA. That is inside the limit, and the LED is a little dimmer. A larger resistor is always the safe direction. On our board every LED gets 330 Ω all the same, so that yours behaves like the text.</details>

2. A friend says: "The pin is set to 4 mA drive strength, so I can leave the resistor out." What is wrong?

<details><summary>Answer</summary>Drive strength does not limit the current. It only describes how much the pin can deliver with a clean voltage. Without the resistor, nothing limits the current, and the pin is overloaded.</details>

3. Somebody wants to use 180 Ω for the red LED and says: "I worked it out, 7.2 mA." Would you wire it?

<details><summary>Answer</summary>No. The arithmetic is right for a drop of 2.0 V: 1.3 V / 180 Ω = 7.2 mA. But 2.0 V is a typical value, not a promise. An LED that keeps only 1.8 V leaves 1.5 V for the resistor, and 1.5 V / 180 Ω = 8.3 mA is over the limit. The resistor has a tolerance too. With 330 Ω the same LED takes 4.5 mA, and there is room for both.</details>

## Recap

- Current needs a closed loop to GND, and Ohm's law gives its size: volts across the resistor divided by ohms.
- One red LED with 330 Ω takes about 4 mA. The limits on a Pi 4B are 8 mA per pin **and** 50 mA for all pins.
- The resistor protects the pin. Drive strength does not.

You know how much may flow. Next you find out where it flows: which holes of a breadboard belong together, and which of the 40 pins is which.
