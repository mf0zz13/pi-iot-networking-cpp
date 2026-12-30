# Two sides of the bus: switch it on, find the chip

**Where we are.** The sensor sits on the breadboard with four wires (lesson 3), and you know what a call looks like (lesson 2). Now the Pi makes that call. If nobody answers, you want to know quickly whether to look at Linux or at a wire. This lesson gives you one test for each.

## First the building, then the room

You visit somebody in an office building. First the building must be open. Then the person must be in the room. If you stand before a locked building, it makes no sense to complain that the person doesn't answer.

```text
 your program
     |  open()
 /dev/i2c-1       exists? allowed?       the Pi's side
     |
 GPIO2, GPIO3
     |  wires
 TMP102 at 0x48   powered? connected?    the chip's side
```

The Pi's side is software. You repair it with commands. The chip's side is metal, and you repair it with the plug pulled. **Always ask the Pi's side first.** It is quicker, and nothing can break.

## Open the building

GPIO2 and GPIO3 are ordinary pins until you tell the Pi to join them to its I2C hardware. That changes the setup of the whole system, so it needs `sudo`:

```text
pi@sentinel:~ $ sudo raspi-config nonint do_i2c 0
pi@sentinel:~ $ sudo apt install -y i2c-tools
```

The first command is the short form of the menu in `sudo raspi-config` (Interface Options, I2C). Mind the `0`. It means "yes, enable", like the exit code of a program that succeeded.

The command writes `dtparam=i2c_arm=on` into `/boot/firmware/config.txt`, so the setting survives a restart. It also loads `i2c-dev`, the part of the kernel that offers the bus to programs as a file. Look at the result. Expected on the Pi, with your own date:

```text
pi@sentinel:~ $ grep i2c_arm /boot/firmware/config.txt
dtparam=i2c_arm=on
pi@sentinel:~ $ ls -l /dev/i2c-1
crw-rw---- 1 root i2c 89, 1 Jan  2 09:12 /dev/i2c-1
```

The `c` is a character device, as with `/dev/gpiochip0`. `root` and the members of the group `i2c` may read and write. Your user `pi` is a member (type `groups`), so from here on you need **no `sudo`**.

You may also see `/dev/i2c-20` and `/dev/i2c-21`. They belong to the HDMI sockets. Leave them alone.

## See it in C++

`demos/bus_check.cpp` asks only the Pi's side. It calls no chip:

```cpp
// Is the Pi's side of the bus ready? Ask this before you blame a wire. Calls no chip.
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
    if (error == ENOENT) std::cout << "  -> no such bus. Is I2C switched on?\n";
    if (error == EACCES) std::cout << "  -> your user may not open it. Is it in the group i2c?\n";
    return 1;
  }

  unsigned long abilities = 0;   // one bit for each thing that this bus can do
  if (::ioctl(bus.get(), I2C_FUNCS, &abilities) < 0) {
    const int error = errno;
    std::cout << path << ": opened, but it is no I2C bus: " << std::strerror(error) << "\n";
    return 1;
  }
  const bool ready = (abilities & I2C_FUNC_I2C) != 0;
  std::cout << path << ": the Pi's side is " << (ready ? "ready" : "NOT able to do what we need") << "\n";
  return ready ? 0 : 1;
}
```

- `O_RDWR` opens for reading and writing. You need both: even asking for a value means sending something first.
- `const int error = errno;` saves the reason before anything else runs.
- `ENOENT` and `EACCES` are the two locked doors. The file isn't there, or you may not open it. They need different repairs, so the program names them.
- `ioctl(…, I2C_FUNCS, &abilities)` asks the driver what this bus can do. The answer is a number full of switches, and a mask from module 04 picks one. A file that is no I2C bus doesn't know the question, and `ioctl` fails.

## Run it

Expected on the Pi, once I2C is switched on:

```text
pi@sentinel:~/course/code $ ./build/m05/bus_check
/dev/i2c-1: the Pi's side is ready
```

And this is a Pi 4B on which nobody has switched it on:

```text
pi@sentinel:~/course/code $ ./build/m05/bus_check
/dev/i2c-1: No such file or directory
  -> no such bus. Is I2C switched on?
```

Try the third case too. Give it a file that is no bus:

```text
pi@sentinel:~/course/code $ ./build/m05/bus_check /dev/null
/dev/null: opened, but it is no I2C bus: Inappropriate ioctl for device
```

"Inappropriate ioctl for device" is the kernel's way of saying: this file doesn't understand that question.

## Knock at every door

`i2cdetect` calls one address after the other and notes who answers in the ninth tick. `-y` skips its question, and `1` is the number of the bus. Expected on the Pi:

```text
pi@sentinel:~ $ i2cdetect -y 1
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

Read it like a hexdump: row `40`, column `8`, that is `0x48`, your sensor. Each `--` is a ninth tick that stayed high. The empty places at both ends are the sixteen reserved addresses.

If the shell can't find the command, use its full path, `/usr/sbin/i2cdetect`.

## When it doesn't look like that

Start at the top. **Switch off and unplug before you touch a wire**, every time.

| What you see | Side | What to do |
|---|---|---|
| `bus_check`: No such file or directory | Pi | the `raspi-config` command above, then `sudo reboot` |
| `bus_check`: Permission denied | Pi | `sudo usermod -aG i2c $USER`, log out, log in |
| only `--` | chip | SDA and SCL swapped? `GND` at pin 9? `V+` at pin 1? Are the pins soldered to the breakout? |
| `49`, `4a` or `4b`, and no `48` | chip | `ADD0` isn't joined to GND. Join it. Don't change the address in a program: the course's programs ask only `0x48` |
| `48` comes and goes | chip | a loose wire, or a breakout that isn't pushed in |
| the scan is very slow, or many numbers appear | chip | SDA or SCL is held down. Is it in one row with `GND`? |
| something gets hot, or the Pi restarts | chip | **pull the plug at once.** Look for a wire on pin 2 or 4, and for `V+` and `GND` in one row |

> **Common mistake:** Pulling out wires because a *program* fails. Run `bus_check` first, then `i2cdetect`. Only if the first is happy and the second shows no `48`, the fault is on the breadboard.

## The wire that is missed too late

Can a chip answer without its supply? It can. Many breakouts have pull-ups between the bus wires and `V+`. If the wire at pin 1 is loose, a little current comes in backwards: from the Pi's pull-ups through SDA and SCL, and through the breakout's pull-ups to the chip. The TMP102 needs very little, so it may answer as if all were well, today. That is no wiring that you want to rely on. So a `48` in the scan proves SDA, SCL and `GND`. **It doesn't prove `V+`.** For that wire you have your finger and your eyes.

## Without a TMP102

Go on. From lesson 9, the programs of the course ask address `0x48` by themselves. If nobody answers, they say so once, and use the temperature of the Pi's own processor, the one you read in module 01. Your LEDs and your button stay real. When the sensor arrives, you wire it as in lesson 3, and no line of code changes.

Without a Pi in front of you, put `NK_SIM=1` before a command from lesson 9 on, and you get a pretend sensor as well.

> **On the bench:** Prove that the `48` is your chip. Switch off, unplug, take out the wire at header pin **3** (SDA), power on, scan. The `48` is gone. Switch off, unplug, put the wire back, and count from the top of the left column before you power on.

## Check yourself

1. `bus_check` says that the Pi's side is ready, and `i2cdetect` shows only `--`. Is it worth running `raspi-config` again?

<details><summary>Answer</summary>No. The Pi called, and nobody answered. Switch off, unplug, and follow the four wires.</details>

2. What does `i2cdetect` know about the chip at `0x48`?

<details><summary>Answer</summary>That somebody pulled SDA low in the ninth tick. It doesn't know which chip it is, or whether it measures anything. Other makers use the same address for other chips.</details>

3. A program that runs as another user, not as `pi`, gets "Permission denied" at `/dev/i2c-1`. What is the right repair, and which one is a bad habit?

<details><summary>Answer</summary>Add that user to the group <code>i2c</code>. Running the program with <code>sudo</code> would work too, but then it may do everything on the system, only to read a thermometer.</details>

## Recap

- `/dev/i2c-1` is the Pi's side. `bus_check` tests it without calling a chip.
- `i2cdetect -y 1` tests the chip's side. We want to see `48`.
- Pi's side first. Wires only with the plug pulled.

Somebody answers. But "somebody is there" is not a temperature. Next you find out what to ask.
