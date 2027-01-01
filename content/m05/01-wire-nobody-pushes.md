# A wire that nobody pushes: the I2C bus

**Where we are.** In module 04 you decoded a freezing temperature from two bytes, `ff 38`. The bytes stood on paper, and a stranger had sent them. Now you get such bytes from a chip on your own breadboard. So far each of your wires carries a single yes or no: LED on, button pressed. This module lets two wires carry whole numbers, and this lesson explains the trick that makes it safe. Nothing gets wired yet.

## Before you start

Log in to the Pi, fetch what has changed in the course, and build this module:

```text
pi@sentinel:~ $ git -C ~/course pull
pi@sentinel:~ $ cd ~/course/code
pi@sentinel:~/course/code $ cmake -S m05-i2c-sensor -B build/m05
pi@sentinel:~/course/code $ cmake --build build/m05 -j2
```

All commands of the lessons run in `~/course/code`. A new login starts in your home folder, so after each one, type `cd ~/course/code` first. Keep the sheet and the pencil from module 04 within reach.

## Why a chip has to do the measuring

There are cheap parts whose voltage rises with the temperature. The Pi can't use them.

> **Pi 4B limit:** The Pi 4B has no analog inputs. A pin reads low or high, and nothing in between, so it can't measure 1.7 volts. Whatever measures the room has to hand the Pi a finished number.

The **TMP102** does that. It is a chip smaller than a grain of rice. It measures its own temperature, turns it into a number of 12 bits, and waits until somebody asks. You buy it on a **breakout board**, a small carrier with pins that fit a breadboard.

Asking and answering happens over **I2C** (say "eye-two-see").

> **Key term — I2C:** a way for one controller, here the Pi, to exchange bytes with several chips over two shared wires. Shared wires like these are called a **bus**.

## Two talkers, one wire

"Shared" is the problem. Sometimes the Pi talks and the chip listens, and sometimes it is the other way round, on the same wire.

Your LED pins can't do that. A GPIO output that is on *pushes* its wire up to 3.3 V, and one that is off *pulls* it down to 0 V. If the Pi pushes while the chip pulls, 3.3 V meets ground with nothing in between. You know this danger from the button in module 03.

So I2C forbids pushing. Think of a roller blind. A spring pulls it up. Anybody may pull it down, and as soon as all hands let go, it goes up by itself. Two people pulling at the same time do no harm. Nobody ever pushes a roller blind up.

**On an I2C wire a chip may do two things only: pull it low, or let go.** The spring is a resistor to 3.3 V, the pull-up from module 03.

```text
 3.3 V --+--------+
        [R]      [R]          pull-ups
         |        |
 SDA ----+--------|----+--------+------
                  |    |        |
 SCL -------------+----|--+-----|--+---
                       |  |     |  |
                      [ Pi ]  [TMP102]

 all let go        -> the wire is high  -> 1
 anyone pulls low  -> the wire is low   -> 0
```

> **Key term — open-drain:** an output that can only pull low or let go. Datasheets use this word for every pin that is meant for a shared wire.

One consequence is worth a line on your sheet: **a wire that nobody pulls reads as 1.** Eight ticks on which nobody says anything look like the byte `ff`. You will meet that byte again.

```visual
file: one-hand-is-enough.html
caption: Let the Pi pull, then the TMP102, then both. Watch the wire and the current.
text: The wire SDA joins the Pi and the TMP102. On the Pi's side a pull-up of 1.8 kΩ leads from 3.3 V to the wire. Each of the two chips has a switch from the wire to GND, and you open or close it: open is "lets go", closed is "pulls low". Nothing in the picture can push the wire up except the pull-up.
  Both let go: no current flows, the wire is high, and it reads as 1.
  Only the Pi pulls: 1.8 mA flow from 3.3 V through the pull-up and the Pi's switch to GND. The wire is low, and it reads as 0.
  Only the TMP102 pulls: the same 1.8 mA flow through the pull-up, along the wire and through the chip's switch. The wire is low, and it reads as 0.
  Both pull: the wire is low, as with one hand. The current is still 1.8 mA, because all of it comes through the one resistor, and then it divides between the two switches. Nobody is harmed.
```

## Two wires, two jobs

| Wire | Stands for | On the Pi | Who pulls it |
|---|---|---|---|
| **SCL** | serial clock | GPIO3, header pin 5 | the Pi, to set the beat |
| **SDA** | serial data | GPIO2, header pin 3 | whoever is talking at the moment |

A bit is the level of SDA **while SCL is high**. While SCL is low, the talker may change SDA for the next bit. So both sides know when a bit counts, and nobody has to agree on a speed beforehand. The Pi's bus makes 100,000 ticks per second unless you change it. For a computer that is slow. For a thermometer it is plenty.

```visual
file: when-a-bit-counts.svg
caption: Four ticks and four bits. SDA counts in the shaded stretches only.
text: Two lines run from left to right, SCL above and SDA below. SCL goes up and down four times. Each stretch in which it is high is shaded, because there SDA counts.
  SDA is high in the first shaded stretch, low in the second and the third, and high in the fourth. So the bits are 1, 0, 0, 1.
  SDA changes twice: from high to low between the first and the second tick, and from low to high between the third and the fourth. Both changes lie in stretches where SCL is low. Between the second and the third tick SDA stays low, because two equal bits follow each other. Only the ticks of SCL show that these are two bits and not one.
```

> **Pi 4B limit:** GPIO2 and GPIO3 are the only pins of the Pi with pull-ups of 1.8 kΩ on the board, and the only ones that lead to this bus. That is why the sensor goes there, and why you need no resistor. The button's spring has about 50 kΩ. It would be too weak here: the wire has to be up again a few millionths of a second after everybody has let go.

## See it in C++

`demos/shared_wire.cpp` plays the wire for every combination of two hands. It also works out the current, with Ohm's law from module 03:

```cpp
// One wire, shared by two chips. Each one may pull it to ground or let go of it, nothing else.
#include <iomanip>
#include <iostream>
#include <vector>

enum class Hand { LetsGo, PullsLow };

// The pull-up lifts the wire. A single hand on it is enough to hold it down.
int level(const std::vector<Hand>& hands) {
  for (const Hand hand : hands) {
    if (hand == Hand::PullsLow) return 0;
  }
  return 1;
}

const char* name(Hand hand) { return hand == Hand::PullsLow ? "pulls low" : "lets go"; }

int main() {
  constexpr double volts = 3.3;
  constexpr double ohms = 1800;   // the pull-up on the Pi's own board
  std::cout << "Pi          TMP102      wire   through the pull-up\n" << std::fixed << std::setprecision(1);
  for (const Hand pi : {Hand::LetsGo, Hand::PullsLow}) {
    for (const Hand chip : {Hand::LetsGo, Hand::PullsLow}) {
      const int wire = level({pi, chip});
      const double milliamps = wire == 1 ? 0.0 : volts / ohms * 1000;
      std::cout << std::left << std::setw(12) << name(pi) << std::setw(12) << name(chip) << wire
                << "      " << milliamps << " mA\n";
    }
  }
}
```

- `enum class Hand` is a type with exactly two values. You met one in the lab of module 01. The calls then say `PullsLow`, and nobody has to remember whether that was 1 or 0.
- `level` is the whole rule: one hand is enough. How many let go doesn't matter.
- `volts / ohms * 1000` is the current through the pull-up, in milliamperes. It flows only while somebody holds the wire down.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m05/shared_wire
Pi          TMP102      wire   through the pull-up
lets go     lets go     1      0.0 mA
lets go     pulls low   0      1.8 mA
pulls low   lets go     0      1.8 mA
pulls low   pulls low   0      1.8 mA
```

Look at the last two columns. If both pull, the wire is low, as with one. The current is the same 1.8 mA, because it all comes through the one resistor. Two chips can't hurt each other on this wire, whatever they do.

> **Common mistake:** Believing that a 1 on the bus is something that a chip *sends*. A chip sends a 0 by pulling, and a 1 by doing nothing. So a high wire alone doesn't tell you whether a chip means a 1, or whether nobody is there. I2C settles that with a bit of its own, before any data travels. The next lesson shows it.

Many breakout boards bring pull-ups of their own, often 4.7 kΩ. Beside the Pi's 1.8 kΩ that makes 1.3 kΩ together, and 3.3 V / 1300 Ω is 2.5 mA. An I2C chip has to be able to pull 3 mA, so one breakout fits. A handful of them on one bus would not.

## A bus at rest

You can look at the two wires before anything is connected. `pinctrl get` only looks, as in module 03. This is a Pi 4B with nothing at header pins 3 and 5:

```text
$ pinctrl get 2,3
 2: ip    pu | hi // GPIO2 = input
 3: ip    pu | hi // GPIO3 = input
```

Nobody pulls, so both are `hi`.

> **On the bench:** Run it on your Pi. If I2C is switched on already, you see `a0` in place of `ip`, and `SDA1` and `SCL1` as names. The `hi` is the same. Remember this picture: in lesson 3 it tells you whether a new wire holds the bus down.

## Check yourself

1. Three chips share SDA. Two let go and one pulls low. What does the Pi read?

<details><summary>Answer</summary>0. One hand is enough to hold the wire down. It is high only if everybody lets go.</details>

2. Why must an I2C chip never push the wire up to 3.3 V, even if it wants to send a 1?

<details><summary>Answer</summary>Another chip may be pulling the same wire to ground at that moment. Then 3.3 V and ground would be joined with no resistor in between. If the chip lets go, a pull-up lifts the wire, and resistors limit the current: about 1.8 mA through the Pi's own pull-up, and a little more if the breakout has pull-ups as well.</details>

3. SDA is high, and SCL is low. Which bit is on the bus?

<details><summary>Answer</summary>None yet. SDA counts only while SCL is high. While SCL is low, the talker may still change it.</details>

## Recap

- On an I2C wire you pull low or let go. A pull-up does the rest, so nobody can cause a short circuit.
- A wire that nobody pulls reads as 1.
- SCL gives the beat, and SDA counts while SCL is high.

Both chips can now use the wire without harm. But how does a chip know that it is meant? The Pi calls it by its number, and that takes nine ticks.
