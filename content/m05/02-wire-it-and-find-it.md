# Wire the TMP102 and find it on the bus

**Where we are.** The breadboard from module 03 carries three LEDs and a button. Lesson 1 explained the two wires of an I2C bus and the answer in the ninth tick. In this lesson you add the sensor with four wires, switch on the Pi's I2C hardware, and get that answer. No sensor yet? Read the section "If you have no TMP102" and carry on.

## Two doors before the chip

Think of visiting somebody in an office building. First the building must be open, and then the person must be in their room. If you stand outside a locked building, it makes no sense to complain that the person does not answer.

Here the building is the Pi's side: Linux must offer the bus as a file, and your user must be allowed to open it. The room is the chip's side: power, ground and two wires. When something fails, first find out **which side** it is on.

```text
 your program
     |  open()
 /dev/i2c-1       exists? allowed?      Pi's side
     |
 GPIO2, GPIO3
     |  wires
 TMP102 at 0x48   powered? connected?   chip's side
```

## Step 1: Power off

> **Safety:** Never add or move a wire while the Pi has power. A wire that slips for a moment can connect 5 V with a signal pin, and that can destroy the processor.

```text
pi@sentinel:~ $ sudo poweroff
```

Your SSH session ends. Wait until the green light on the board has stopped blinking, then unplug the USB-C cable. Now the red light is off as well.

## Step 2: Know the four pins

You use one end of the header, the end next to the microSD card. **Pin 1 is in the corner, in the inner row.** The odd numbers run along the inner row, the even numbers along the edge of the board.

```text
        inner row     edge of the board
 3V3        1  |  2   5V   <- never
 SDA GPIO2  3  |  4   5V   <- never
 SCL GPIO3  5  |  6   GND
     GPIO4  7  |  8
 GND        9  | 10
 (red LED) 11  | 12
```

> **Safety:** The sensor gets **3.3 V, never 5 V**. The chip works from 1.4 V to 3.6 V, and 4 V is the most it survives. The breakout's pull-ups are connected to its supply pin. With 5 V there, they would also pull GPIO2 and GPIO3 up to 5 V, and the Pi's pins do not tolerate that. Pins 2 and 4 are the 5 V pins, right beside pins 1 and 3. Count twice.

## Step 3: Four wires

Leave everything from module 03 where it is. You don't move a single wire.

1. Press the breakout into the breadboard. In module 03 the right half, columns f to j, stayed empty from row 1 to row 23, and the gap separates it from the LEDs. Put the breakout's row of pins into column g, for example in rows 8 to 13, with the board pointing away from the gap. It then covers columns h to j, and column f stays free for the wires. Each pin must be in a **different** row. If two pins share a row, they are connected.

```text
         a b c d e     f g h i j
    8    . . . . .     w P # # #
    9    . . . . .     w P # # #
   10    . . . . .     w P # # #
   11    . . . . .     w P # # #
   12    . . . . .     . P # # #
   13    . . . . .     . P # # #

 P  pin of the breakout    #  under its board
 w  wire to the Pi, in the same row as its pin
```

   The left half is drawn empty here, but the yellow LED and its resistor from module 03 sit there. The order of the six pins differs from board to board, so your four wires may be in other rows. **Go by the printed labels, not by this picture.**
2. Connect the wires in this order:

| Order | From the breakout | To the Pi | Why in this order |
|---|---|---|---|
| 1 | `GND` | pin 9 | ground first: every voltage is measured against it |
| 2 | `SDA` | pin 3 | |
| 3 | `SCL` | pin 5 | |
| 4 | `V+` or `VCC` | pin 1 (3V3) | power last, when everything else is right |

3. Leave `ALT` free. Leave `ADD0` free too, if your board connects it to GND, as most do. If your board's description says that it does not, run a short wire from `ADD0` to `GND` on the breadboard.
4. Check it from the other side. Put a finger on each wire at the Pi and say the pin number, then follow it to the breakout and read the label. Nine wires now leave the Pi, from pins 1, 3, 5, 9, 11, 13, 14, 15 and 16. **Pins 2 and 4 are empty.**

The ground rail from module 03 goes to pin 14, and the sensor's ground goes to pin 9. Both are the same ground inside the Pi.

Lay the breadboard as far from the Pi as the wires allow. The processor heats the board and the air around it. The sensor measures its own temperature, so a sensor beside the Pi reports the Pi.

Now plug the power back in, wait a minute, and log in again.

## Step 4: Switch on I2C

GPIO2 and GPIO3 are ordinary GPIO pins until you tell the Pi to connect them to its I2C hardware. This needs `sudo`, because it changes the setup of the whole system:

```text
pi@sentinel:~ $ sudo raspi-config nonint do_i2c 0
pi@sentinel:~ $ sudo apt install -y i2c-tools
```

The first command is the short form of the menu `sudo raspi-config`, Interface Options, I2C. Mind the `0`: here it means "yes, enable". The command writes the line `dtparam=i2c_arm=on` into `/boot/firmware/config.txt`, where the setting survives a restart. It also loads a part of the kernel called `i2c-dev`, which offers the bus to programs as a file.

```text
pi@sentinel:~ $ grep i2c_arm /boot/firmware/config.txt
pi@sentinel:~ $ ls -l /dev/i2c-1
pi@sentinel:~ $ groups
```

Expected on the Pi: the first command prints `dtparam=i2c_arm=on` with no `#` in front. The second prints a line like this (your date will differ):

```text
crw-rw---- 1 root i2c 89, 1 Dec 24 09:12 /dev/i2c-1
```

It says that `root` and members of the group `i2c` may read and write. The third command lists your groups, and `i2c` should be one of them. The first user on Raspberry Pi OS is a member from the start. So from here on you need **no `sudo`**.

If `/dev/i2c-1` is missing, run `sudo reboot` and look again. You may also see `/dev/i2c-20` and `/dev/i2c-21`. Those belong to the HDMI connectors. Leave them alone.

## Step 5: Call every door

`i2cdetect` calls one address after the other and notes who answers. `-y` skips its question, and `1` is the bus number.

```text
pi@sentinel:~ $ i2cdetect -y 1
```

Expected on the Pi:

```text
     0  1  2  3  4  5  6  7  8  9  a  b  c  d  e  f
00:                         -- -- -- -- -- -- -- --
10: -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- --
20: -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- --
30: -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- --
40: -- -- -- -- -- -- -- -- 48 -- -- -- -- -- -- --
50: -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- --
60: -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- --
70: -- -- -- -- -- -- -- --
```

Read it like a hexdump: row `40`, column `8`. That is `0x48`, your sensor. Each `--` is a ninth tick that stayed high. The empty places are reserved addresses, which the tool leaves out.

If the shell cannot find the command, use its full path, `/usr/sbin/i2cdetect`.

## When it doesn't look like that

**Switch the Pi off before you touch any wire**, every time.

| What you see | Side | What to check |
|---|---|---|
| `/dev/i2c-1`: No such file or directory | Pi | Step 4 again, then `sudo reboot` |
| Permission denied | Pi | `groups` must list `i2c`. If not: `sudo usermod -aG i2c $USER`, log out, log in |
| Only `--` everywhere | chip | V+ on pin 1? GND on pin 9? SDA and SCL swapped? Pins of the breakout soldered to its board? |
| `49`, `4a` or `4b`, no `48` | chip | `ADD0` is not on GND. Power off and connect it to `GND`. Don't change the address in a program instead: `open_bench()` asks only `48` |
| `48` comes and goes | chip | A loose wire, or a breakout that only sits loosely on its pins |
| The scan is very slow, or many numbers appear | chip | SDA or SCL is stuck: is it touching ground, or in a row with another pin? |
| A part feels hot, or the Pi restarts | chip | **Unplug at once.** Look for 5 V on V+, or V+ and GND in one row |
| An LED or the button stopped working | chip | A wire from module 03 came loose. Compare with module 03 |

## If you have no TMP102

Go on without it. In every program from now on, `open_bench()` asks address `0x48`. If nobody answers, it says so once and uses the temperature of the Pi's own processor, the one you read in module 01. Your LEDs and your button stay real. The numbers are higher, around 40 to 60 °C, and they follow the processor's work, not the weather. When the part arrives, wire it as above. No line of code changes.

**No Pi at hand?** `NK_SIM=1` in front of a command gives you a pretend sensor as well.

## See it in C++

This program checks only the Pi's side. If it is happy and `i2cdetect` shows nothing, the problem is on the breadboard.

```cpp
// Lesson 2 — is the Pi's side of the bus ready? Checks the software before you blame a wire.
//   bus_check [DEVICE]
#include <fcntl.h>
#include <linux/i2c-dev.h>
#include <linux/i2c.h>
#include <sys/ioctl.h>

#include <cerrno>
#include <cstring>
#include <iostream>
#include <string>

#include "nk/unique_fd.hpp"

int main(int argc, char** argv) {
  const std::string path = argc > 1 ? argv[1] : "/dev/i2c-1";

  const nk::UniqueFd bus(::open(path.c_str(), O_RDWR | O_CLOEXEC));
  if (!bus) {
    const int error = errno;   // keep it: printing may change errno
    std::cout << path << ": " << std::strerror(error) << "\n";
    if (error == ENOENT) std::cout << "  -> I2C is switched off. See lesson 2, step 4.\n";
    if (error == EACCES) std::cout << "  -> your user is not in the group i2c. Type: groups\n";
    return 1;
  }

  unsigned long abilities = 0;   // one bit for each thing the bus hardware can do
  if (::ioctl(bus.get(), I2C_FUNCS, &abilities) < 0) {
    std::cout << path << " is not an I2C bus: " << std::strerror(errno) << "\n";
    return 1;
  }
  const bool transactions = (abilities & I2C_FUNC_I2C) != 0;
  std::cout << path << " is open. Transactions: " << (transactions ? "yes" : "NO") << "\n";
  return transactions ? 0 : 1;
}
```

- **`O_RDWR`** opens for reading and writing. You need both, because even asking for a value means sending something first.
- **`UniqueFd`** from module 02 closes the bus on every way out.
- **`const int error = errno;`** saves the reason before anything else runs.
- **`ENOENT` and `EACCES`** are the two locked doors: the file does not exist, or you may not open it. Two reasons, two different repairs.
- **`ioctl(…, I2C_FUNCS, &abilities)`** asks a question about the bus. You used `ioctl` for GPIO lines in module 03. The answer is a number whose bits are flags, so a mask picks out the one we care about.

## Run it

Expected on the Pi, after step 4:

```text
pi@sentinel:~/course/code $ ./build/m05/bus_check
/dev/i2c-1 is open. Transactions: yes
```

And this is what it printed on a machine without I2C:

```text
/dev/i2c-1: No such file or directory
  -> I2C is switched off. See lesson 2, step 4.
```

> **Common mistake:** Pulling wires out because a *program* fails. Ask the two sides in order: `bus_check` first, then `i2cdetect`. Only if the first is happy and the second shows no `48`, power off and look at the wires.

> **On the bench:** Prove to yourself that `48` is your chip. Power off, take out the V+ wire at the Pi, power on, and scan again. The `48` is gone. Power off, put the wire back on **pin 1**, and check the pin twice before you power on.

## Check yourself

1. `bus_check` says "Transactions: yes", and `i2cdetect` shows only `--`. Is it worth running `raspi-config` again?

<details><summary>Answer</summary>No. The Pi's side works. Nobody answered on the wires, so power off and check V+, GND, SDA and SCL.</details>

2. Why is a sensor on 5 V dangerous for the Pi, although the sensor only "talks" by pulling wires low?

<details><summary>Answer</summary>The pull-up resistors on the breakout go to its supply. With 5 V there, they lift SDA and SCL towards 5 V as soon as everybody lets go, and the Pi's pins only tolerate 3.3 V.</details>

3. What does the `0` mean in `raspi-config nonint do_i2c 0`?

<details><summary>Answer</summary>"Yes, enable". It looks like "off", but 0 stands for success and yes here, like the exit code of a program.</details>

## Recap

- Power off first, ground first, power wire last, and 3.3 V only: pins 9, 3, 5, 1.
- `/dev/i2c-1` is the Pi's side, and the `48` in `i2cdetect` is the chip's side. Check them in that order.
- Without a TMP102, the course's programs use the processor's temperature and say so.

You know that the chip is there. The next lesson asks it something: you read your first two bytes out of a register.
