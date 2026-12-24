# Just enough electricity to light one LED safely

**Where we are.** In module 02 you gave every descriptor one owner, and wrote `nk::UniqueFd` for it. Until now your programs only touched files. In this module they switch real lights. A bug in a file program costs you a file, but a mistake in wiring can cost you the Pi. So this lesson comes first, and it needs no parts and no power.

## Water in a pipe

Picture a tank of water on a shelf with a hose leading down to the floor.

- The height of the tank decides how hard the water pushes. That is **voltage**, measured in volts (V).
- The amount of water that flows per second is **current**, measured in amperes (A). Our currents are thousandths of an ampere: milliamperes (mA).
- A narrow piece of hose slows the flow. That is **resistance**, measured in ohms (Ω).

More push gives more flow. A narrower hose gives less.

Here the picture stops helping. Water runs out of an open hose, but electricity does not run out of an open wire. Current flows only in a closed loop, from a point of higher voltage back to the point we call 0 V.

> **Key term — GND:** "ground", the common 0 V point of a circuit. Every loop on your breadboard starts at a pin of the Pi and ends at GND. All GND pins of the Pi are connected to each other inside the board.

## Ohm's law

For a resistor, the three quantities are tied together:

```text
            voltage across it (V)
current  =  ---------------------       I = U / R
             its resistance (Ω)
```

Volts divided by ohms gives amperes. Multiply by 1000 for milliamperes. That is all the electrical arithmetic this course needs.

## What an LED does

An LED, a light-emitting diode, is not a resistor. Three facts matter:

1. **It has a direction.** Current passes from the long leg to the short leg. Turned round, it stays dark. At our 3.3 V that does no harm.
2. **It takes a nearly fixed voltage for itself.** For a red one this is about 2.0 V, and for ordinary yellow and green ones slightly more. We call it the **voltage drop**.
3. **It does not limit its own current.** Give it a little more than its drop, and the current shoots up until something is damaged.

The third fact is why there is always a resistor in line with an LED. The LED takes its 2.0 V, the resistor gets what is left, and Ohm's law tells you the current:

```text
 GPIO pin                                     GND
  3.3 V --->[ resistor 330 Ω ]--->[ LED ]---> 0 V
             gets 1.3 V            keeps 2.0 V

 current = (3.3 - 2.0) V / 330 Ω = 0.0039 A = 3.9 mA
```

It is one loop with no side road, so the same 3.9 mA goes through the pin, the resistor and the LED. For the same reason it does not matter which of the two comes first.

## What a pin of the Pi 4B can give

The Pi has pins that a program can switch between 0 V and 3.3 V. They are called **GPIO** pins, for general-purpose input/output. They are made for signals, not for power.

> **Pi 4B limit:** Design for at most **8 mA from one GPIO pin** and at most **50 mA from all GPIO pins together**. GPIO works at 3.3 V. A pin connected to 5 V can be destroyed, and the processor with it.

| | One red LED, 330 Ω | Three LEDs | Our limit |
|---|---|---|---|
| Per pin | 3.9 mA | 3.9 mA at most | 8 mA |
| All pins | 3.9 mA | about 12 mA (3 × 3.9) | 50 mA |

So we use about half of what one pin may give, and a quarter of what all may give. That is a comfortable place to be. An LED is easy to see at 3 or 4 mA.

### Why other pages say 16 mA

You will read "16 mA per pin" in many tutorials. That number belongs to older Pis. Each pin has a setting called **drive strength**. It says how much current the pin can deliver while its voltage still counts as a clean 3.3 V. On the older processors the setting went up to 16 mA. The Pi 4B has a different processor, the BCM2711. Its pins start at 4 mA and go no higher than 8 mA.

Drive strength sounds like a safety limiter, and it is not one. A pin set to 4 mA does not stop at 4 mA. Connect it straight to GND, switch it on, and far more current flows than the pin was built for. Nothing in the Pi will step in. **The resistor is what protects the pin.**

> **Common mistake:** "It worked without a resistor." It may, for a while. The LED is bright, the pin is overloaded, and the damage shows up weeks later as a pin that does nothing.

## The breadboard

A breadboard is a plastic block full of holes, with metal strips hidden inside. Push two legs into holes of the same strip, and they are connected. No soldering is needed.

```text
   -  +     a b c d e     f g h i j
   |  |
   |  |  1  o-o-o-o-o     o-o-o-o-o
   |  |  2  o-o-o-o-o     o-o-o-o-o
   |  |  3  o-o-o-o-o     o-o-o-o-o
   |  |
  rails       left     gap    right
```

| Part of the board | What is connected inside |
|---|---|
| Holes a to e of one row | all five, and nothing else |
| Holes f to j of the same row | all five, but **not** to a to e |
| Different rows | not connected |
| A rail, the long line beside − or + | all its holes, along the board |

The gap in the middle separates the left half from the right half. On long boards the rails may also be cut in half at the middle. You can see it when the coloured line has a break.

> **Common mistake:** Putting both legs of a part into the same row, for example an LED in 5a and 5b. The strip connects the legs to each other, and the LED is no longer part of any loop. It stays dark. The two legs of a part belong in two different rows.

### Read the rings before you trust a resistor

A resistor carries its value as coloured rings. Some have four rings, some have five. Three values look almost alike, and one of them is dangerous for us:

| Value | Four rings | Five rings | Red LED takes |
|---|---|---|---|
| **330 Ω** | orange, orange, **brown**, gold | orange, orange, black, **black**, brown | 3.9 mA |
| 33 Ω | orange, orange, **black**, gold | orange, orange, black, **gold**, brown | 39 mA |
| 3300 Ω | orange, orange, **red**, gold | orange, orange, black, **brown**, brown | 0.4 mA |

The last ring is the tolerance, and it may have another colour on yours. Start reading at the other end. A resistor has no direction in the circuit, only for your eyes.

> **Safety:** Count the rings first. "Orange, orange, black" is the start of a good 330 Ω resistor with five rings, and also of a 33 Ω resistor with four. The 33 Ω one would let through about five times what a pin may give. If you are not sure about a resistor, don't use it.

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
- The limits are named constants at the top. When someone tells you a different number, there is one place to look.
- The drops are typical values. Yours differ by a few tenths of a volt, which changes the current by less than 1 mA.
- The loop tries 100 Ω as well, because "a bit brighter" is what everybody wants next.

## Run it

```text
pi@sentinel:~/course/code $ cmake -S m03-gpio -B build/m03
pi@sentinel:~/course/code $ cmake --build build/m03 -j2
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

Look at the second half. With 100 Ω, the sum for all pins is still fine. Each single pin is over its limit. Both limits must hold, so check both.

You may meet LEDs labelled "pure green" with a drop of about 3 V. For those, 0.3 V is left for the resistor, and less than 1 mA flows. That LED is healthy but dim.

> **On the bench:** Leave the Pi off. Take the breadboard out of its bag and find the gap, one row of five holes, and the − rail. Sort your parts: three LEDs, and three resistors that you have checked, ring by ring, against the table above. Hold up one LED and find its long leg.

## Check yourself

1. You have only 470 Ω resistors for the red LED. What current flows, and is it allowed?

<details><summary>Answer</summary>(3.3 − 2.0) V / 470 Ω = 0.00277 A, about 2.8 mA. That is allowed. The LED is a little dimmer. A larger resistor is always the safe direction.</details>

2. A friend says: "The Pi 4B pin is set to 4 mA drive strength, so I can leave the resistor out." What is wrong?

<details><summary>Answer</summary>Drive strength does not limit the current. It only describes how much the pin can deliver with a clean voltage. Without the resistor, nothing limits the current, and the pin is overloaded.</details>

3. The LED's long leg is in 5e and its short leg in 5d. Everything else is right. What do you see?

<details><summary>Answer</summary>Nothing. Holes a to e of row 5 are one piece of metal, so both legs are connected to each other. The way to GND should go on from the short leg's own row, and nothing leads there now. The loop is open: 0 mA, and no harm done. It would be different if row 5 were also joined to GND. Then the resistor would get the full 3.3 V, and 3.3 V / 330 Ω = 10 mA is over our limit for one pin.</details>

## Recap

- Current needs a closed loop to GND, and Ohm's law gives its size: volts across the resistor divided by ohms.
- One LED with 330 Ω takes about 4 mA. The limits on a Pi 4B are 8 mA per pin and 50 mA for all pins.
- The resistor protects the pin. Drive strength does not.

You know what may flow and where. Next you find the right pins among the 40, and build the circuit.
