# A pin that listens: the pull-up

**Where we are.** In lesson 4 you asked the kernel for a line and drove it as an output. Your button sits between GPIO23 and GND, and has only been asked by a tool so far. Reading it with your own program takes one more idea from electricity, because an input pin with nothing connected to it does not read 0. It reads anything.

## A door that nobody holds

An input pin does not push or pull. It looks at the voltage on its wire: near 3.3 V reads as high, near 0 V as low.

With the button pressed, the wire is connected to GND, so the pin reads low. And with the button open? Then the wire leads nowhere. Think of a swing door with no latch: every draught moves it. A pin that nothing holds picks up tiny disturbances from the air and from your hand. This is called a **floating** input.

The door needs a weak spring that holds it in one position, and that a hand can easily overcome.

> **Key term — pull-up resistor:** a large resistor from the pin to 3.3 V. It holds the pin high while nothing else is connected. The Pi has one inside for each GPIO pin, and you switch it on with a flag.

```text
          inside the Pi         on the breadboard
      3.3 V
        |
     [ ~50 kΩ ]  the pull-up
        |
 pin ---+------ header pin 16 ----[ button ]---- GND
        |
     reads the voltage here

 button open:     pulled up to 3.3 V      reads HIGH
 button pressed:  connected to 0 V        reads LOW
```

While you press, a current flows from 3.3 V through the pull-up to GND. Ohm's law: 3.3 V / 50,000 Ω = 0.07 mA. The large resistor is already in the loop. That is why the button needs none on the breadboard.

> **Pi 4B limit:** This is only true for an input. If a program made GPIO23 an *output*, set it high, and you pressed the button, the pin would be connected straight to GND with no resistor in between. Drive strength would not save it. So in this course GPIO23 is never requested as an output.

## The wrong spring

The Pi has a second kind of resistor inside, the pull-*down*. It is about as large, a weak spring to the other side, to 0 V. After power-on, that is the one that GPIO23 has switched on. For our button it is useless:

| Inside the Pi | Button open reads | Button pressed reads |
|---|---|---|
| **pull-up** | high | low |
| pull-down, as after power-on | **low** | low |
| neither | anything | low |

Look at the second row. Open and pressed look exactly the same. A program that forgets to ask for the pull-up on a Pi that was just switched on does not see random values. It sees a button that is pressed all the time.

**Remember:** ask for the pull-up in every request. If you ask for nothing, you get whatever is set, and that is the wrong one after power-on, or the right one because the last program happened to leave it there.

Both kinds stand in the output of `pinctrl -p` in lesson 2: `pu` means pull-up, and `pd`, as in the line of GPIO23, means pull-down.

## Pressed means low

Look at the first row again: pressed is low and released is high. That is the wrong way round for our heads.

> **Key term — active-low:** a signal that means "yes" when the voltage is low.

You could write `!` in front of every reading, and one day forget one. It is better to tell the kernel once. With the flag `GPIO_V2_LINE_FLAG_ACTIVE_LOW`, the kernel turns the value round for you. From then on 1 means **active**, and active means pressed.

| | Voltage at the pin | Value without the flag | Value with `ACTIVE_LOW` |
|---|---|---|---|
| button open | 3.3 V | 1 | 0 |
| button pressed | 0 V | 0 | **1** |

Nothing changes on the wire. Only the kernel's answer does.

```visual
file: pull-up.html
caption: Press and let go with each of the three choices. With which one can the program see your finger?
text: On the left is the inside of the Pi: 3.3 V, the pull-up, the pin GPIO23, the pull-down and GND. On the right is the breadboard: the button between the pin's wire and GND. Below stands what the program gets. You choose which resistor is on, and whether the button is open or pressed. There are six cases.
  Pull-up, open: the wire is at 3.3 V and the pin reads HIGH. The value is 1 without the flag and 0 with ACTIVE_LOW: not pressed.
  Pull-up, pressed: the button connects the wire to GND, and that is stronger than the pull-up. The pin reads LOW. The value is 0 without the flag and 1 with ACTIVE_LOW: pressed.
  Pull-down, open: the wire is at 0 V and the pin reads LOW. The value with ACTIVE_LOW is 1, and the program believes that the button is pressed. Pull-down, pressed: exactly the same.
  Neither, open: nothing holds the wire. It floats, the pin reads anything, and the value may be 0 or 1. Neither, pressed: the wire is at 0 V, and the value with ACTIVE_LOW is 1.
  So only with the pull-up are open and pressed two different, certain values.
```

## See it in C++

`demos/button_level.cpp` looks at the button ten times a second and prints what changes. With the argument `turned` it asks for the second flag:

```cpp
// Looks at the button on GPIO23 ten times a second, for ten seconds, and prints what changes.
//   button_level          the voltage as it is: 1 is high, 0 is low
//   button_level turned   turned round by the kernel: 1 is pressed, 0 is not
#include <fcntl.h>
#include <linux/gpio.h>
#include <sys/ioctl.h>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string_view>
#include <system_error>
#include <thread>

#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

// NK_SIM=1 means: keep away from real pins. This program has no pretend ones, so it has to stop.
bool simulated() {
  const char* value = std::getenv("NK_SIM");
  return value != nullptr && std::string_view(value) == "1";
}

nk::UniqueFd request_button(bool turned) {
  const nk::UniqueFd chip(open("/dev/gpiochip0", O_RDWR | O_CLOEXEC));
  if (!chip) nk::throw_errno("open /dev/gpiochip0");
  gpio_v2_line_request request{};
  request.offsets[0] = 23;
  request.num_lines = 1;
  request.config.flags = GPIO_V2_LINE_FLAG_INPUT | GPIO_V2_LINE_FLAG_BIAS_PULL_UP;
  if (turned) request.config.flags |= GPIO_V2_LINE_FLAG_ACTIVE_LOW;
  if (ioctl(chip.get(), GPIO_V2_GET_LINE_IOCTL, &request) < 0) nk::throw_errno("request GPIO23");
  return nk::UniqueFd(request.fd);
}

int read_value(int line_fd) {
  gpio_v2_line_values values{};
  values.mask = 1;  // "I ask about the first line of my request"
  if (ioctl(line_fd, GPIO_V2_LINE_GET_VALUES_IOCTL, &values) < 0) nk::throw_errno("read GPIO23");
  return (values.bits & 1) != 0 ? 1 : 0;
}

int main(int argc, char** argv) {
  if (simulated()) {
    std::cerr << "button_level: NK_SIM=1 is set, and this program needs real pins\n";
    return 2;
  }
  try {
    const nk::UniqueFd button = request_button(argc > 1 && std::string_view(argv[1]) == "turned");
    std::this_thread::sleep_for(std::chrono::milliseconds(10));  // the spring is weak: give it a moment
    int last = read_value(button.get());
    std::cout << "at the start: " << last << std::endl;
    for (int look = 0; look < 100; ++look) {
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
      const int now = read_value(button.get());
      if (now != last) std::cout << "now: " << now << std::endl;
      last = now;
    }
    std::cout << "looked 100 times\n";
  } catch (const std::system_error& e) {
    std::cerr << "button_level: " << e.what() << "\n";
    return 1;
  }
  return 0;
}
```

- `request_button` fills in the form from lesson 4. Two flags are new, `INPUT` and `BIAS_PULL_UP`. "Bias" is the kernel's word for the spring.
- `|=` adds one more flag to those that are there already.
- `request_button` returns a `UniqueFd`. The chip is closed at the end of the function, and the line lives on in `main`.
- `read_value` sets the mask, asks, and looks at the first switch of the answer.

## Run it

Expected on the Pi. During the ten seconds, press the button once for about a second:

```text
pi@sentinel:~/course/code $ ./build/m03/button_level
at the start: 1
now: 0
now: 1
looked 100 times
pi@sentinel:~/course/code $ ./build/m03/button_level turned
at the start: 0
now: 1
now: 0
looked 100 times
```

The same finger, the same wire, and the opposite numbers. In the second run, 1 means "pressed", and that is how the rest of the course reads it.

If something else happens, use this table. Shut down and unplug before you move a wire, and after the next login, go back with `cd ~/course/code`.

| What you see | Likely cause |
|---|---|
| nothing changes when you press | the button's wire is not on header pin 16, or 26j has no way to the − rail |
| always as if pressed | both wires on legs of the same contact; use the diagonal ones, 24e and 26f |
| changes without a touch | a loose wire |

Now tap the button as briefly as you can, several times. Some taps don't show up. The program looks once every 100 ms, and a short tap can begin and end between two looks. You could look more often, and the processor would be busy with looking, all day long, at a button that nobody presses.

> **On the bench:** Run `pinctrl get 23` after the program. It shows `pu`: the kernel left the pull-up as your program had set it. Then `sudo reboot`, log in, and run `pinctrl get 23` again, before any other program. Expected on the Pi: `pd`, the wrong spring from the table.

## Check yourself

1. A program requests GPIO23 right after power-on as an input with `ACTIVE_LOW`, and forgets the pull-up. The button is open. What value does it read?

<details><summary>Answer</summary>1, "pressed", all the time. The pull-down from power-on holds the pin low, and <code>ACTIVE_LOW</code> turns low into 1.</details>

2. Why is 50 kΩ a good size for a pull-up, and 100 Ω a bad one?

<details><summary>Answer</summary>While the button is pressed, 3.3 V lie across the resistor. With 50 kΩ that costs 0.07 mA. With 100 Ω it would be 33 mA. The spring only has to win against nothing, so it may be weak.</details>

3. You turn on `ACTIVE_LOW`. What voltage is at the pin while the button is open?

<details><summary>Answer</summary>Still 3.3 V. The flag changes the number that the kernel reports, not the electricity.</details>

## Recap

- An input that nothing holds floats. The pull-up holds the open button high, and pressing pulls it low.
- After power-on, GPIO23 has the pull-down. Ask for the pull-up every time.
- `ACTIVE_LOW` lets the kernel turn the value round: 1 means pressed.

Looking ten times a second misses short taps. The kernel is there all the time. In the next lesson it takes notes for you.
