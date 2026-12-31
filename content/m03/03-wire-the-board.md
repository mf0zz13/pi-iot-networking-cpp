# Wire the board: three LEDs and a button

**Where we are.** Your three resistors are checked (lesson 1), and you know which holes and which header pins you mean (lesson 2). Now the parts go together. This is the only circuit of the course. You build it today, add a sensor in module 05, and never rewire it.

Take your time. Twenty careful minutes now save many hours of suspecting your code later.

> **Safety:** Two rules, always. **Wire only while the Pi has no power.** That means shut down and unplugged. **Nothing on this breadboard ever touches a 5 V pin.** If something gets hot or smells, unplug the Pi first and think afterwards.

## The plan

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

Follow the current: from W into row 1, through the resistor to row 5, through the LED to row 6, and through G to the rail. The resistor only protects the pin if W is in **row 1**. A signal wire in row 5 would go round it.

The three LEDs and the button together:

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

```visual
file: diagonal-legs.svg
caption: You can't see from outside which legs are joined. The diagonal is right in both cases.
text: The button is drawn twice, seen from above, with its four legs in 24e, 24f, 26e and 26f. The two drawings show the two ways in which the legs can be joined inside.
  In the first, 24e is joined to 26e, and 24f to 26f. In the second, 24e is joined to 24f, and 26e to 26f. Legs that are joined stay joined, also when nobody presses. Between the two pairs lies the contact, and a press closes it.
  We use 24e and 26f, the diagonal. They belong to different pairs in both drawings, so only a press joins them.
  With 24e and 26e it would be a matter of luck. In the second drawing a press joins them. In the first they are always joined, and the button would seem to be pressed all the time.
```

The button has no resistor of its own. Lesson 5 shows why it doesn't need one, as long as GPIO23 is only ever an input.

Here is the whole board. Lay it to the right of the Pi, with the USB sockets of the Pi pointing down, as in lesson 2. The header then lies beside column a. The + rail stays empty.

```visual
file: finished-board.svg
caption: All five wires, all four jumpers, and the way of the current through the red LED. A large dot is the end of a wire or a leg.
text: On the left is the header of the Pi with its pins 1 to 18, and on the right the breadboard with the rails − and +, the columns a to j and the rows 1 to 26. Everything is where the table says.
  Five wires leave the Pi. Pin 11 goes to 1a, pin 13 to 8a, pin 15 to 15a and pin 16 to 24a. Pin 14 goes to the − rail. No wire is on pins 2 and 4, which carry 5 V. The + rail is empty.
  The resistors of 330 Ω go from 1b to 5b, from 8b to 12b and from 15b to 19b. The red LED stands in 5e and 6e, the yellow one in 12e and 13e, the green one in 19e and 20e, each with its long leg in the upper hole. The button stands across the gap, in 24e, 24f, 26e and 26f.
  Four jumpers lead to the − rail: from 6a, 13a, 20a and 26j. The one from 26j runs round the lower end of the board. Where a wire crosses the rail without a dot, it only passes over it.
  The loop of the red LED is drawn thick, with arrows: from pin 11 to 1a, through the resistor to row 5, through the LED to row 6, from 6a to the − rail, along the rail, and back to pin 14.
```

## Build it, in this order

**1. Switch off and unplug.** Shut the Pi down:

```text
pi@sentinel:~ $ sudo poweroff
```

Wait until the green light on the board has stopped blinking. Then pull the USB-C plug.

**2. Parts first.** On the breadboard, away from the Pi: three resistors, three LEDs, the button. Check the long leg of each LED. Bend the resistor legs so that they reach over four rows, and make sure that bare legs don't touch each other. The button needs a firm push.

**3. Ground next.** The four jumpers to the − rail (male-to-male): from 6a, 13a, 20a and 26j. All four go to the **same** − rail, the one beside column a.

**4. Ground to the Pi.** One male-to-female wire from the − rail to header pin **14**.

**5. Signals last.** One at a time, and count the pins each time: 1a to pin 11, 8a to pin 13, 15a to pin 15, 24a to pin 16.

Why this order? The signal wires lead straight to the processor. When they go in, everything behind them is finished, and the resistors are in place.

**6. Check before you connect the power.** It is not enough to see that the right pins and holes are taken. If two wires are swapped, they still are. So follow each wire with your finger from one end to the other:

| From header pin | To | What must come next |
|---|---|---|
| 11 | 1a | the resistor from 1b to 5b, then the red LED |
| 13 | 8a | the resistor from 8b to 12b, then the yellow LED |
| 15 | 15a | the resistor from 15b to 19b, then the green LED |
| 16 | 24a | the button, **without** a resistor |
| 14 | the − rail | the four jumpers |

> **Safety:** Look twice at 11 and 16. If these two are swapped, GPIO17 leads straight to the button. As soon as a program switches the "red LED" on, a press would connect a pin at 3.3 V to GND, with nothing in between.

Then the rest, point by point:

- [ ] No other wire leaves the Pi. Header pins 1, 2, 4 and 17 are empty: no 3V3 and no 5V in use.
- [ ] The four jumpers start in 6a, 13a, 20a and 26j. None starts in an LED's upper row: 5, 12 or 19.
- [ ] All four jumpers and the wire from pin 14 end on the **same** − rail. If its coloured line has a break, they are all on the same side of it.
- [ ] Each resistor is 330 Ω. Four rings: orange, orange, brown, gold. Five rings: orange, orange, black, black, brown.
- [ ] Each LED has its long leg in the upper row (5e, 12e, 19e) and its short leg one row below (6e, 13e, 20e).
- [ ] No bare metal touches other bare metal, and no loose wire lies on the Pi.

**7. Now the power.** Plug in the USB-C cable. All three LEDs should stay dark, because these pins of the Pi start as inputs. Give the Pi a minute, then log in with SSH as usual.

| What happens | What you do |
|---|---|
| something gets hot, smells or smokes | pull the plug **at once** |
| an LED shines already | it is not on the pin you think. Log in, `sudo poweroff`, unplug, and follow the wires again |
| the login fails, and nothing else is odd | wait two minutes and try again. Then use the table in module 01, "Log in with SSH" |

A login that fails doesn't mean that Linux is off. The Pi may still be starting, or the network is slow. If you pull the plug while it writes, you can damage the microSD card. If you really can't get in, wait until the green light has been quiet for a while, and only then unplug and go through the list again.

## First light, without writing code

> **Safety:** From here on, commands switch real pins. Run them only on this Pi, with this board. Another Linux computer may have a `/dev/gpiochip0` too, and its line 17 can be anything. The tools of this section know nothing about pretend parts.

**No board in front of you?** Read this lesson and lessons 4 to 6 without running their programs. `bounce` in lesson 7, `panel` in lesson 8, `pipe_events` and `toggle` in lesson 9, the tutorial with `NK_SIM=1` and the tests of the lab need no pins, and run on any Linux computer.

Test the wiring with a finished tool before you trust a program of your own. If it fails, the wiring is the reason, and not your code.

```text
pi@sentinel:~ $ sudo apt install -y gpiod
pi@sentinel:~ $ gpioset -c gpiochip0 17=1
```

`gpiochip0` is the kernel's name for the pins on your header, and `17=1` means: GPIO17 on. Expected on the Pi: the red LED lights up, and the command keeps running. It holds the pin until you stop it with Ctrl-C.

After Ctrl-C the LED probably stays lit. The kernel takes the pin back, and what it does with it then is its own decision. To switch the LED off, set it to 0 and leave at once:

```text
pi@sentinel:~ $ gpioset -c gpiochip0 -t 0 17=0
```

Now yellow and green in the same way, always all three steps: on, Ctrl-C, off.

```text
pi@sentinel:~ $ gpioset -c gpiochip0 27=1
pi@sentinel:~ $ gpioset -c gpiochip0 -t 0 27=0
pi@sentinel:~ $ gpioset -c gpiochip0 22=1
pi@sentinel:~ $ gpioset -c gpiochip0 -t 0 22=0
```

**Remember:** giving a pin back does not switch it off. Whoever lights an LED also puts it out.

Now the button. This tool only listens:

```text
pi@sentinel:~ $ gpioget -c gpiochip0 -b pull-up -l -p 10ms 23
```

Expected on the Pi: `"23"=inactive`. Hold the button down and run it again: `"23"=active`. Lesson 5 explains `-b` and `-l`.

> **Safety:** Use `gpioset` with 17, 27 and 22 only, never with **23**. `gpioset` turns a pin into an output. With `23=1`, a press on the button would connect a pin at 3.3 V straight to GND, with no resistor in between.

The commands need no `sudo`. The file `/dev/gpiochip0` belongs to the group `gpio`, and your user `pi` is a member. Type `groups` to see it.

## Nothing lights up

Work from top to bottom, and change one thing at a time. **Shut down and unplug before you move a wire.**

| What you see | Likely cause | What to do |
|---|---|---|
| `Permission denied` | your user is not in the group `gpio` | `sudo usermod -aG gpio $USER`, log out, log in |
| `Device or resource busy` | another program holds the pin | stop the other `gpioset` or demo; `gpioinfo -c gpiochip0` lists the users |
| No error, one LED dark | LED the wrong way round | turn it: long leg towards the resistor |
| No error, one LED dark | wire on the wrong header pin | count again from pin 1; GPIO17 is pin **11**, not pin 17 |
| No error, one LED dark | a leg is one row off | compare with the table, hole by hole |
| No error, **all** LEDs dark | no way back to ground | − rail to pin 14? Same − rail for all? Break in the rail? |
| One LED very dim | wrong resistor, or a "pure green" LED | compare the rings; read the end of lesson 1 |
| Button always `active` | both wires on legs of the same contact | use the diagonal legs, 24e and 26f |
| Button always `inactive` | wire not on pin 16, or 26j has no way to the − rail | count again; check the jumper |

**Still dark? Swap.** This tells you on which side the fault is.

1. Stop every program that holds a pin, with Ctrl-C. Then `sudo poweroff`, wait until the green light has stopped blinking, unplug.
2. Swap the two wires **at header pins 11 and 13**, and touch nothing else. Pin 16 still leads to 24a.
3. Power on, and set 17 and then 27, each with its Ctrl-C and its `-t 0 …=0`. The colours are exchanged now: 17 is yellow and 27 is red.
4. If the same LED is dark as before, look at its side: its wire, its resistor, the LED itself. If the fault moved to the other LED, look at the header pin.
5. Before you do anything else, undo the swap: `sudo poweroff`, wait for the green light once more, unplug. Put the wires back, pin 11 to 1a and pin 13 to 8a, and go through step 6 again. Only then power on.

## See it in C++

`demos/led_walk.cpp` lights the LEDs one after the other. It uses `nk::GpioOutput`, a class that you will write yourself in this module's lab. Until then the program is built with the finished copy in `netkit/include`, so it works today:

```cpp
// Lights the three LEDs one after the other, so you can compare the board with the text.
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <vector>

#include "nk/gpio.hpp"

struct Wire {
  std::string color;
  unsigned gpio;        // the number that software uses
  unsigned header_pin;  // the place where the wire is plugged in
};

// NK_SIM=1 means: keep away from real pins. This program has no pretend ones, so it has to stop.
bool simulated() {
  const char* value = std::getenv("NK_SIM");
  return value != nullptr && std::string_view(value) == "1";
}

int main() {
  if (simulated()) {
    std::cerr << "led_walk: NK_SIM=1 is set, and this program needs real pins\n";
    return 2;
  }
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

- `simulated()` looks for `NK_SIM=1`, a setting that you can put in front of a command. In this course it means "no real pins". This program has nothing to pretend with, so it stops before it touches the chip. The tutorial explains `std::getenv`.
- The `Wire` table holds both numbers. Only the GPIO number goes to the class. The header pin is printed for your eyes.
- `nk::GpioOutput led(wire.gpio);` asks the kernel for the pin. If that fails, it throws a `std::system_error`, as you know it from module 02.
- `led.set(false)` comes before the object ends. The class gives the pin back when it is destroyed, but it does **not** switch the LED off for you. It is the same with `gpioset`.

## Run it

Since the login in step 7 you are in your home folder, and the program is not there. So go to the course folder first. Expected on the Pi, with two seconds of light for each line:

```text
pi@sentinel:~ $ cd ~/course/code
pi@sentinel:~/course/code $ ./build/m03/led_walk
GPIO17 (header pin 11): the red LED is on
GPIO27 (header pin 13): the yellow LED is on
GPIO22 (header pin 15): the green LED is on
all off
```

If the text says red and yellow lights up, two wires are swapped. Shut down and unplug, then fix it.

With `NK_SIM=1` in front, the program leaves the pins alone, on every computer:

```text
pi@sentinel:~/course/code $ NK_SIM=1 ./build/m03/led_walk
led_walk: NK_SIM=1 is set, and this program needs real pins
```

> **On the bench:** Take a photo of the working circuit, from straight above. When something stops working in module 13, you can compare.

## Check yourself

1. All three LEDs are dark, there is no error message, and the LEDs are the right way round. Which single wire do you check first?

<details><summary>Answer</summary>The one from the − rail to header pin 14. All three loops share it. One fault that explains everything is more likely than three separate ones.</details>

2. The red LED works, but its wire is in 5a and not in 1a. What is wrong with that?

<details><summary>Answer</summary>The current goes from row 5 straight into the LED, and the resistor is left out. Nothing limits the current. "It lights up" does not mean "it is wired correctly". Shut down, unplug, and move the wire to 1a.</details>

3. Why do the signal wires go in last?

<details><summary>Answer</summary>They lead straight to the processor. By then the resistors and the ground are in place and checked, so a signal wire never meets a half-built circuit. And the Pi is unplugged in any case.</details>

## Recap

- Shut down and unplug first. Then parts, ground, signals, check, power. Checking means following each wire to both ends.
- The signal wire goes to the far end of the resistor: rows 1, 8 and 15.
- Test the wiring with `gpioset` and `gpioget` before you suspect your code. GPIO23 is never an output.

`gpioset` has shown that the wiring is right. But what did it say to the kernel? In the next lesson, you say it yourself.
