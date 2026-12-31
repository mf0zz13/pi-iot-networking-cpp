# Where does it flow? Strips and pins

**Where we are.** In lesson 1 you worked out that one LED with a 330 Ω resistor takes about 4 mA, and that current needs a closed loop. In a drawing the loop is a line. On your desk it runs through metal that you can't see, inside a breadboard, and starts at one of 40 pins that all look the same. This lesson makes both visible. Nothing gets wired yet.

## Metal under the holes

Think of a row of houses that share one garden path. You may enter through any gate, and you are on the same path. A breadboard is a plastic block full of such gates. Under the holes lie metal strips. Two legs pushed into holes of the same strip are connected, without soldering.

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

A hole has a name made of its row and its column: 5e is row 5, column e. On long boards the rails may be cut in half at the middle. You can see it where the coloured line has a break.

So a part does its work only if its two legs stand in **two different** strips:

```text
 LED in 5d and 5e            LED in 5e and 6e

 row 5  o-o-o-L-s            row 5  o-o-o-o-L
 row 6  o-o-o-o-o            row 6  o-o-o-o-s

 both legs on one strip:     the current must go
 the LED is bypassed         through the LED
```

> **Common mistake:** Putting both legs of a part into the same strip: the same row, on the same side of the gap. The strip connects the legs to each other, and the LED is no longer a step on the way. It stays dark, and the way to GND in the next row is never reached.

Try it before you hold real parts. The current comes from the pin into row 1, goes through the resistor, and arrives at row 5, where the LED's long leg stands in 5e. A jumper joins row 6 to the − rail, and the rail leads to GND. Where may the short leg go?

```visual
file: short-leg.html
caption: Choose a hole for the short leg. Which strip does it stand on, and is the loop closed?
text: A part of a breadboard, rows 1 to 7, with the strips of metal under the holes made visible. The wire from the pin is in 1a. The resistor of 330 Ω goes from 1b to 5b. The LED's long leg is in 5e. A jumper leads from 6a to the − rail, and the rail to GND. You choose the hole for the LED's short leg.
  In 5d, both legs stand on the strip of row 5, a to e. The LED is bypassed, nothing leads from row 5 to row 6, and it stays dark.
  In 6e, the short leg stands on another strip, row 6, a to e. That one leads to GND. The loop is closed, and the LED is lit.
  In 6g it is row 6 again, but beyond the gap, on the strip f to j. That strip is not joined to 6a to 6e. The LED stays dark.
  In 7e it is one row too far. The strip of row 7 leads nowhere, and the LED stays dark.
```

| Short leg in | It stands on the strip | The LED |
|---|---|---|
| 5d | row 5, a to e: the same as the long leg | dark, it is bypassed |
| **6e** | row 6, a to e, which leads to GND | **lit** |
| 6g | row 6, f to j, beyond the gap | dark, the strip leads nowhere |
| 7e | row 7, a to e | dark, the strip leads nowhere |

6b, 6c or 6d would do as well as 6e: they are the same piece of metal. (6a holds the jumper already.)

## Two numbers for every pin

The header is the double row of 40 metal pins on the Pi. Each pin has a place, and some pins have a name as well.

> **Key term — header pin number:** the place, counted from 1 to 40. You use it when you plug in a wire.

> **Key term — GPIO number:** the name that the processor and all software use. GPIO17 is at header pin 11. It is also called the BCM number.

A theatre seat is a good comparison. "Third row, fifth seat" is a place. The name on the reservation is something else, and it doesn't tell you where to sit.

Hold the Pi with the USB sockets pointing down. The header is then on the right side. Pin 1 is at the top left of the header, near the microSD end, and pin 2 is beside it, at the edge of the board. Odd numbers go down the left column, even numbers down the right.

```text
   Pi 4B header, top half (USB sockets point down)

              pin   pin
     3V3  -->  1  |  2  <--  5V   KEEP AWAY
   GPIO2  -->  3  |  4  <--  5V   KEEP AWAY
   GPIO3  -->  5  |  6  <--  GND
   GPIO4  -->  7  |  8  <--  GPIO14
     GND  -->  9  | 10  <--  GPIO15
* GPIO17  --> 11  | 12  <--  GPIO18
* GPIO27  --> 13  | 14  <--  GND      *
* GPIO22  --> 15  | 16  <--  GPIO23   *
     3V3  --> 17  | 18  <--  GPIO24

 * = the five pins of this module
```

| What | GPIO | Header pin | Later it will mean |
|---|---|---|---|
| Red LED | GPIO17 | 11 | error |
| Yellow LED | GPIO27 | 13 | busy, connecting |
| Green LED | GPIO22 | 15 | healthy, online |
| Push button | GPIO23 | 16 | user input |
| Ground rail | GND | 14 | the way back for all four |

**Why pin 14 for the ground?** The Pi has eight GND pins, all connected to each other inside the board, so any of them would work. Pin 14 lies in the middle of the pins that we use, and far from the two 5 V pins. GND pin 9 stays free on purpose, together with pins 1, 3 and 5: the temperature sensor needs these four in module 05.

> **Pi 4B limit:** Look at the table once more: no 3V3 and no 5V. The LEDs get their 4 mA from the GPIO pins themselves. That works because we stay below 8 mA per pin. It also means that no supply wire can slip into a wrong hole.

## See it in C++

"Connect the LED to pin 22", says a web page. Which one? `demos/which_pin.cpp` shows both readings of a number:

```cpp
// "Pin 22": which one is meant? Shows both readings of a number on the Pi's 40-pin header.
//   which_pin NUMBER
#include <array>
#include <iostream>
#include <string>
#include <string_view>

// Header pins 1 to 40 of a Pi 4B, in the order of their places.
constexpr std::array<std::string_view, 40> header{
    "3V3",    "5V",     "GPIO2",  "5V",     "GPIO3",  "GND",    "GPIO4",  "GPIO14",
    "GND",    "GPIO15", "GPIO17", "GPIO18", "GPIO27", "GND",    "GPIO22", "GPIO23",
    "3V3",    "GPIO24", "GPIO10", "GND",    "GPIO9",  "GPIO25", "GPIO11", "GPIO8",
    "GND",    "GPIO7",  "GPIO0",  "GPIO1",  "GPIO5",  "GND",    "GPIO6",  "GPIO12",
    "GPIO13", "GND",    "GPIO19", "GPIO16", "GPIO26", "GPIO20", "GND",    "GPIO21"};

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: which_pin NUMBER\n";
    return 2;
  }
  const std::string number = argv[1];

  std::cout << "as a name:   ";
  bool found = false;
  for (std::size_t i = 0; i < header.size(); ++i) {
    if (header[i] == "GPIO" + number) {
      std::cout << "GPIO" << number << " is at header pin " << i + 1 << "\n";
      found = true;
    }
  }
  if (!found) std::cout << "no GPIO" << number << " on the header\n";

  std::cout << "as a place:  ";
  found = false;
  for (std::size_t i = 0; i < header.size(); ++i) {
    if (std::to_string(i + 1) == number) {
      std::cout << "header pin " << number << " is " << header[i]
                << (header[i] == "5V" ? "   KEEP AWAY" : "") << "\n";
      found = true;
    }
  }
  if (!found) std::cout << "no header pin " << number << "\n";
  return 0;
}
```

- The table is the header, read from left to right and from top to bottom. Its order is the place, and its content is the name.
- `i + 1`, because places are counted from 1 and an array from 0.
- `header[i] == "GPIO" + number` compares a view with a string. Both are text, so that works.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m03/which_pin 22
as a name:   GPIO22 is at header pin 15
as a place:  header pin 22 is GPIO25
pi@sentinel:~/course/code $ ./build/m03/which_pin 17
as a name:   GPIO17 is at header pin 11
as a place:  header pin 17 is 3V3
pi@sentinel:~/course/code $ ./build/m03/which_pin 4
as a name:   GPIO4 is at header pin 7
as a place:  header pin 4 is 5V   KEEP AWAY
```

Three numbers, and each time two different pins. The last one shows what is at stake. Someone writes "pin 4" and means GPIO4. You count to the fourth pin, and a wire that belongs to the processor's 3.3 V world sits on 5 V.

**Remember:** software takes the GPIO number, your fingers take the header pin number. When a text says only "pin", find out which one it means before you plug anything in.

The Pi can tell you itself. `pinctrl -p` prints one line per header pin, in the order of the places. Expected on the Pi, soon after power-on, for the first six pins and for our button:

```text
$ pinctrl -p
 1: 3v3
 2: 5v
 3: ip    pu | hi // GPIO2 = input
 4: 5v
 5: ip    pu | hi // GPIO3 = input
 6: gnd
...
16: ip    pd | lo // GPIO23 = input
```

The number and the name are what you compare with the table in the program. Lesson 5 explains the `pu` and the `pd`. Use `pinctrl` only to look: it can also change pins, and it asks nobody.

> **On the bench:** Shut the Pi down with `sudo poweroff` and unplug it. Then put a finger on header pin 1 and count to 11, 13, 14, 15 and 16. Count on the board itself, and not only in the picture. Then take the breadboard and find the gap, one row of five holes, and the − rail beside column a.

## Check yourself

1. A resistor has one leg in 8b and the other in 12b. A wire is in 12e. Is the wire connected to the resistor?

<details><summary>Answer</summary>Yes. 12b and 12e are on the same strip, holes a to e of row 12. In 12f the wire would be on the other side of the gap, and not connected.</details>

2. The LED's long leg is in 5e and its short leg in 5d. The jumper to the − rail is in 6a. What current flows?

<details><summary>Answer</summary>None. Both legs are on the strip of row 5, and nothing leads from row 5 to row 6. The loop is open. It would be different if row 5 itself were joined to GND. Then the resistor would get the full 3.3 V, and 3.3 V / 330 Ω = 10 mA is over our limit for one pin.</details>

3. Your program switches GPIO27 on. Which header pin goes to 3.3 V?

<details><summary>Answer</summary>Pin 13. Header pin 27 is another pin, GPIO0. We don't use it.</details>

## Recap

- Five holes of one row and one side are one piece of metal. The two legs of a part belong in different strips.
- A pin has a place on the header and a GPIO number: 11 is GPIO17, 13 is GPIO27, 15 is GPIO22, 16 is GPIO23.
- Our ground rail goes to pin 14. Pins 1, 3, 5 and 9 stay free, and 2 and 4 are never used.

You can now read a wiring plan. Next you build one.
