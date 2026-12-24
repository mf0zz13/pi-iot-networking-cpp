# Wire the board: three LEDs and a button

**Where we are.** In lesson 1 you worked out that an LED with a 330 Ω resistor takes about 4 mA, and what the 8 mA and 50 mA limits mean. The parts are sorted in front of you. Now they go together. This is the only circuit of the course: you build it today, add a sensor in module 05, and never rewire it.

Take your time here. Twenty careful minutes now save many hours of suspecting your code later.

> **Safety:** Two rules, always. **Wire only while the Pi has no power.** That means shut down and unplugged. **Nothing on this breadboard ever touches a 5 V pin.** If something gets hot or smells, unplug the Pi first and think afterwards.

## Two numbers for every pin

The header is the double row of 40 metal pins. Each pin has a place, and some pins also have a name.

> **Key term — header pin number:** the place, counted from 1 to 40. You use it when you plug in a wire.

> **Key term — GPIO number:** the name that the processor and all software use. GPIO17 sits at header pin 11. It is also called the BCM number.

Compare it with a cinema: "row 3, seat 5" is a place, and the ticket's number is something else. Mixing the two up is the most common wiring mistake there is.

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

 * = the five pins we use today
```

| What | GPIO | Header pin | Later it will mean |
|---|---|---|---|
| Red LED | GPIO17 | 11 | error |
| Yellow LED | GPIO27 | 13 | busy, connecting |
| Green LED | GPIO22 | 15 | healthy, online |
| Push button | GPIO23 | 16 | user input |
| Ground rail | GND | 14 | the way back for all four |

The Pi has eight GND pins, and any of them would work. We take pin 14 because it lies among the pins we use and far from the 5 V pins. Pins 1, 3, 5 and 9 stay free: the temperature sensor needs them in module 05.

> **Pi 4B limit:** Look at the table: no 3V3 and no 5V. The LEDs get their 4 mA from the GPIO pins themselves. That works because we stay below 8 mA per pin. It also means that no supply wire on the board can slip into the wrong hole.

## The plan of the board

Each LED uses the same pattern: signal wire → resistor → long leg, short leg → ground. Rows 1, 5 and 6 belong to the red one:

```text
  -            a b c d e     f g h i j
 rail    1     W R . . .     . . . . .
  |      2     . | . . .     . . . . .
  |      3     . | . . .     . . . . .
  |      4     . | . . .     . . . . .
  |      5     . R . . L     . . . . .
  G======6     G . . . s     . . . . .

 W  wire to the Pi       L  LED, long leg
 R  resistor, two legs   s  LED, short leg
 G  jumper to the - rail
```

Follow the current: from W into row 1, through the resistor to row 5, through the LED to row 6, and through G to the rail. The resistor only protects the pin if W is in row 1. A signal wire in row 5 would go round it. The three LEDs and the button together:

| Part | Wire from the Pi | Resistor | Long leg | Short leg | Jumper to − rail |
|---|---|---|---|---|---|
| Red | pin 11 → 1a | 1b to 5b | 5e | 6e | 6a |
| Yellow | pin 13 → 8a | 8b to 12b | 12e | 13e | 13a |
| Green | pin 15 → 15a | 15b to 19b | 19e | 20e | 20a |
| Button | pin 16 → 24a | none | legs in 24e, 24f, 26e, 26f | | 26j |

The button sits across the gap:

```text
  -            a b c d e     f g h i j
 rail   24     W . . . B [ ] B . . . .
  |     25     . . . .   [ ]   . . . .
  |     26     . . . . B [ ] B . . . G
  |                                  |
  G==================================+
```

A push button of this kind has four legs, but only two contacts. The legs are joined in pairs inside, and it is hard to see which. So we use two legs that lie **diagonally** opposite: 24e and 26f. They always belong to different contacts, whichever way round the button sits. Pressing it connects row 24 on the left with row 26 on the right.

It has no resistor of its own. Lesson 4 shows why it doesn't need one, as long as GPIO23 is only ever an input.

## Build it, in this order

**1. Switch off and unplug.** Shut the Pi down:

```text
pi@sentinel:~ $ sudo poweroff
```

Wait until the green light on the board has stopped blinking. Then pull the USB-C plug.

**2. Parts first.** On the breadboard, away from the Pi: three resistors, three LEDs, the button. Check the long leg of each LED. Bend the resistor legs down so that they reach over four rows, and make sure that bare legs do not touch each other. The button needs a firm push.

**3. Ground next.** The four jumpers to the − rail (male-to-male): from 6a, 13a, 20a and 26j. All four go to the **same** − rail, the one beside column a.

**4. Ground to the Pi.** One male-to-female wire from the − rail to header pin **14**.

**5. Signals last.** One at a time, and count the pins each time: 1a to pin 11, 8a to pin 13, 15a to pin 15, 24a to pin 16.

Why this order? The wires to the Pi are the ones that can do damage. When they go in, everything behind them is finished and checked.

**6. Check before you connect the power.** Put your finger on each point:

- [ ] Header pins 1, 2, 4 and 17 are empty: no 3V3 and no 5V in use.
- [ ] Exactly five wires leave the Pi: pins 11, 13, 14, 15, 16. Count from pin 1 again.
- [ ] Pin 14 goes to the − rail and not to the + rail.
- [ ] Between pins 11, 13, 15 and their LEDs there is a resistor each time.
- [ ] The signal wires sit in rows 1, 8 and 15, at the far end of the resistors, and not in the LED rows 5, 12 and 19.
- [ ] Each resistor is 330 Ω. Four rings: orange, orange, brown, gold. Five rings: orange, orange, black, black, brown. A four-ring one with black in third place is 33 Ω: take it out.
- [ ] Each LED has its long leg on the resistor's side.
- [ ] No part has both legs in the same row.
- [ ] No bare metal touches other bare metal, and no loose wire lies on the Pi.

**7. Now the power.** Plug in the USB-C cable. All three LEDs should stay dark, because the Pi's pins start as inputs. An LED that shines already is not on the pin you think: unplug, and count again. Otherwise log in with SSH as usual. If you cannot log in, unplug and go through the list again.

## First light, without writing code

Test the wiring with a finished tool before you trust a program of your own. If it fails, you know that the wiring is the reason.

```text
pi@sentinel:~ $ sudo apt install -y gpiod
pi@sentinel:~ $ gpioset -c gpiochip0 17=1
```

`gpiochip0` is the kernel's name for the pins on your header. `17=1` means: GPIO17 on. Expected on the Pi: the red LED lights up, and the command keeps running. `gpioset` holds the pin until you stop it with Ctrl-C. Now try `27=1` and `22=1`.

> **Safety:** Use `gpioset` with 17, 27 and 22 only, never with **23**. `gpioset` turns a pin into an output. With `23=1`, a press on the button would connect a pin at 3.3 V straight to GND, with no resistor in between.

After Ctrl-C an LED may stay on or go off; you can't rely on either. To switch it off, set it to 0 and leave at once: `gpioset -c gpiochip0 -t 0 17=0`.

The commands need no `sudo`. The file `/dev/gpiochip0` belongs to the group `gpio`, and your user `pi` is a member. Type `groups` to see it.

## Nothing lights up

Work from top to bottom, and change one thing at a time. **Shut down and unplug before you move a wire.**

| What you see | Likely cause | What to do |
|---|---|---|
| `Permission denied` | your user is not in the group `gpio` | `sudo usermod -aG gpio $USER`, log out, log in |
| `Device or resource busy` | another program holds the pin | stop the other `gpioset` or demo; `gpioinfo -c gpiochip0` lists the users |
| `command not found` | the tool is missing | `sudo apt install -y gpiod` |
| No error, one LED dark | LED the wrong way round | turn it: long leg towards the resistor |
| No error, one LED dark | wire on the wrong header pin | count again from pin 1; GPIO17 is pin **11**, not pin 17 |
| No error, one LED dark | a leg is one row off, or both are in one row | compare with the table, hole by hole |
| No error, all LEDs dark | no way back to ground | − rail to pin 14? Same − rail for all? Break in the rail? |
| One LED very dim | wrong resistor, or a "pure green" LED | compare the rings; read the end of lesson 1 |
| Still dark | the LED, the wire or the pin | swap test, below |

**The swap test.** Power off. Swap the wires at header pins 11 and 13. Power on, and set 17 and then 27. If the fault stayed with the same LED, the LED's side is bad: its wire, resistor or the LED itself. If the fault moved to the other LED, look at the header pin. Put the wires back afterwards.

## See it in C++

`demos/led_walk.cpp` lights the LEDs one after the other. It uses `nk::GpioOutput`, a class you will write yourself in this module's lab. Until then the program is built with the finished copy in `netkit/include`, so it works today:

```cpp
// Lights the three LEDs one after the other, so you can compare the board with the text.
#include <chrono>
#include <iostream>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include "nk/gpio.hpp"

struct Wire {
  std::string color;
  unsigned gpio;        // the number that software uses
  unsigned header_pin;  // the place where the wire is plugged in
};

int main() {
  const std::vector<Wire> wires{{"red", 17, 11}, {"yellow", 27, 13}, {"green", 22, 15}};
  try {
    for (const Wire& wire : wires) {
      nk::GpioOutput led(wire.gpio);
      led.set(true);
      std::cout << "GPIO" << wire.gpio << " (header pin " << wire.header_pin << "): the "
                << wire.color << " LED is on" << std::endl;
      std::this_thread::sleep_for(std::chrono::seconds(2));
      led.set(false);
    }
  } catch (const std::system_error& e) {
    std::cerr << "led_walk: " << e.what() << "\n";
    return 1;
  }
  std::cout << "all off\n";
  return 0;
}
```

- The `Wire` table holds both numbers, GPIO and header pin. Only the GPIO number goes to the class. The other one is printed for your eyes.
- `nk::GpioOutput led(wire.gpio);` asks the kernel for the pin. If that fails, it throws a `std::system_error`, as you know it from module 02.
- `led.set(false)` comes before the object ends. The class gives the pin back when it is destroyed, but it does not switch the LED off for you. As with `gpioset`, you should not rely on what a pin does after that.
- `led` is destroyed at the end of each turn of the loop, so the pin is free again.

## Run it

Expected on the Pi, with two seconds of light for each line:

```text
pi@sentinel:~/course/code $ cmake --build build/m03 -j2
pi@sentinel:~/course/code $ ./build/m03/led_walk
GPIO17 (header pin 11): the red LED is on
GPIO27 (header pin 13): the yellow LED is on
GPIO22 (header pin 15): the green LED is on
all off
```

If the text says red and yellow lights up, two wires are swapped. Power off, then fix it. On a computer without these pins you get one line instead: `led_walk: open /dev/gpiochip0: No such file or directory`.

> **On the bench:** Take a photo of the working circuit, from straight above. When something stops working in module 13, you can compare.

## Check yourself

1. A tutorial says "connect the LED to pin 22". What do you have to ask first?

<details><summary>Answer</summary>Which numbering is meant. GPIO22 is header pin 15, our green LED. Header pin 22 is a different pin, GPIO25.</details>

2. All three LEDs are dark, there is no error message, and the LEDs are the right way round. Which single wire do you check first?

<details><summary>Answer</summary>The one from the − rail to header pin 14. All three loops share it. One fault that explains all symptoms is more likely than three separate ones.</details>

3. Why do the signal wires go in last?

<details><summary>Answer</summary>They lead straight to the processor. By then the resistors and the ground are in place and checked, so a signal wire never meets a half-built circuit. And the Pi is unplugged in any case.</details>

## Recap

- Software uses GPIO numbers, and your fingers use header pin numbers: 17 → 11, 27 → 13, 22 → 15, 23 → 16, and the ground rail at pin 14.
- Unplug first. Then parts, ground, signals, check, power.
- Test the wiring with `gpioset` before you suspect your code.

`gpioset` has shown that the wiring is right. But what did it say to the kernel? In the next lesson, you say it yourself.
