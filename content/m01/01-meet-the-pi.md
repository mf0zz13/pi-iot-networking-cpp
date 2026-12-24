# Meet the Pi: parts, first boot and your first program

**Where we are.** This is the first module, so nothing is assumed except basic C++ or C#: variables, functions, loops, classes. By the end of the course you will have built a small device that measures temperature, reports it across the internet and obeys commands sent back to it. Today's problem is more modest: the board on your desk has no operating system, no screen and no keyboard, and you need to run C++ on it.

## A computer you reach through the network

A Raspberry Pi 4B is a full computer on one board. It has a processor, memory and a network connection. What sets it apart from your laptop is the double row of 40 metal pins along one edge. Those pins let a program switch a light on or read a sensor.

You will not plug a screen or keyboard into it. The device you are building will not have them either. You type on your laptop, and the commands travel over your home network and run on the Pi. A computer used this way is called **headless**.

```text
 your laptop                      Raspberry Pi 4B
+-------------+   home network   +-----------------+
| a terminal  | ---------------> | Linux runs your |
| window      | <--------------- | commands here   |
+-------------+   text both ways +-----------------+
```

> **Key term — Linux:** the operating system on the Pi. Its core, the **kernel**, is the one program that controls the hardware. Every other program has to ask the kernel for what it needs. Lesson 3 is about how that asking works.

## The parts for the whole course

There is one shopping list. Everything goes on one breadboard, in one circuit, and later modules never ask for more.

| Part | Quantity | First used | What it is for |
|---|---|---|---|
| Raspberry Pi 4 Model B, any memory size | 1 | module 01 | the computer |
| Official 5 V / 3 A USB-C power supply | 1 | module 01 | steady power |
| microSD card, 16 GB or larger, and a way to write it from your laptop | 1 | module 01 | the Pi's disk |
| Breadboard | 1 | module 03 | holds parts without soldering |
| Jumper wires, male-to-female | 10 or more | module 03 | Pi pins to breadboard |
| Jumper wires, male-to-male | a few | module 03 | breadboard to breadboard |
| LEDs: 1 red, 1 yellow, 1 green | 3 | module 03 | error, busy, healthy |
| 330 Ω resistors | 3 | module 03 | protect the LEDs and the Pi |
| Push button for breadboards | 1 | module 03 | user input |
| TMP102 temperature breakout board, header pins already soldered | 1 | module 05 | the real sensor |

If the TMP102 is late or missing, keep going. The course falls back to the temperature sensor inside the Pi's own processor, which is also the one you use today.

> **Safety:** **Nothing is wired in this module.** Leave the breadboard and the loose parts in their bag, and keep metal objects away from the 40 pins while the Pi has power. Its pins work at 3.3 volts, and a wire that touches a 5-volt pin and a signal pin together can destroy the processor. Module 03 teaches safe wiring.

## Put Linux on the card

The Pi has no built-in disk. It starts from the microSD card, so you prepare the card on your laptop. This erases the card.

1. Download **Raspberry Pi Imager** from raspberrypi.com/software and start it.
2. Device: **Raspberry Pi 4**.
3. OS: open **Raspberry Pi OS (other)** and choose **Raspberry Pi OS Lite (64-bit)**. "Lite" means no desktop. You will not see a desktop, so don't spend memory on one.
4. Storage: your microSD card. Read the name and the size twice.
5. Customisation. These settings replace the screen and keyboard you don't have:

| Setting | Value | Why |
|---|---|---|
| Hostname | `sentinel` | the Pi's name on your network |
| Localisation | your country's capital, then check the time zone | correct local time, and the Wi-Fi rules of your country |
| User | name `pi`, and a password you choose | your account on the Pi |
| Wi-Fi | your network name and password | skip it if you use a cable |
| Remote access | SSH enabled, with password | without it you cannot log in |

   Leave anything else the page offers switched off.

6. Write, confirm, and let the verification finish.

Put the card in the Pi and connect power. The first start takes a few minutes, because the system sets itself up.

> **Common mistake:** Skipping the customisation page. The Pi then starts normally, but with no Wi-Fi, no user and no remote login, and it looks dead. Write the card again; nothing is broken.

## Log in with SSH

**SSH** gives you a command line on another computer, over an encrypted connection. Open a terminal on your laptop: Terminal on macOS or Linux, PowerShell on Windows. Type:

```text
ssh pi@sentinel.local
```

Read it as "user `pi`, on the machine called `sentinel`, on my local network". The first time, SSH says it does not know this machine and asks whether to continue. Answer `yes`. Then type your password. Nothing appears while you type it; that is normal.

Expected on the Pi, after some welcome text:

```text
pi@sentinel:~ $
```

This is the **prompt**. It names the user, the machine and the folder you are in. From here on, every command in this course runs on the Pi unless the text says "on your laptop". Where a command is long, the prompt is shortened to `$`. You type only what comes after it.

| Problem | What to try |
|---|---|
| `Could not resolve hostname` | Wait two minutes. Then look up the Pi's address in your router's list of devices, and use `ssh pi@ADDRESS`. |
| `Connection refused` | The first start may not be finished; wait two minutes. If it stays, remote access was not enabled. Write the card again. |
| `REMOTE HOST IDENTIFICATION HAS CHANGED` | Expected after you rewrite the card. On your laptop: `ssh-keygen -R sentinel.local`, then log in again. |

## Install the tools

```text
$ sudo apt update
$ sudo apt full-upgrade -y
$ sudo apt install -y build-essential cmake gdb strace git
$ sudo apt install -y man-db manpages-dev
```

`apt` downloads and installs software. `sudo` runs one command as the administrator, called **root** on Linux. It may ask for your password. You need `sudo` here because these commands change the whole system. Compiling and running your own programs does not need it.

Now the course files. They belong in the folder `~/course`, where `~` means your home folder, `/home/pi`. They live in a private GitHub repository, so you sign in first, using GitHub's own tool. It shows a code to type into the browser on your laptop:

```text
pi@sentinel:~ $ sudo apt install -y gh
pi@sentinel:~ $ gh auth login
pi@sentinel:~ $ gh repo clone mf0zz13/pi-iot-networking-cpp ~/course
```

If you have the files in a folder called `course` on your laptop instead, copy them from there. On your laptop: `scp -r course pi@sentinel.local:`

## See it in C++

Your first program on the Pi asks Linux what it is running on. It is already in the course files, as `m01-pi-bench/demos/hello_pi.cpp`:

```cpp
// Asks Linux which machine this program is running on.
#include <sys/utsname.h>  // uname()
#include <iostream>
#include <thread>         // hardware_concurrency()

int main() {
  utsname info{};  // a struct that Linux fills in for us
  if (uname(&info) != 0) {
    std::cerr << "uname failed\n";
    return 1;
  }
  std::cout << "host name:    " << info.nodename << "\n";
  std::cout << "system:       " << info.sysname << " " << info.release << "\n";
  std::cout << "processor:    " << info.machine << "\n";
  std::cout << "cores:        " << std::thread::hardware_concurrency() << "\n";
  std::cout << "pointer size: " << sizeof(void*) * 8 << " bits\n";
  return 0;
}
```

The lines that matter:

- `#include <sys/utsname.h>` is not standard C++. It comes with Linux and declares `uname()`. Much of this course uses headers like it.
- `utsname info{};` makes an empty struct. `uname(&info)` passes its address, and Linux fills it in. This is a common pattern: you provide the space, the kernel provides the content.
- `if (uname(&info) != 0)` checks the result. Linux functions report failure through their return value. They do not throw exceptions, so nobody will tell you if you forget to look.
- `return 0;` reports success to whoever started the program.

> **Coming from C#:** There is no runtime underneath this program. The compiler produces machine code for this processor, and Linux runs it directly. A program compiled on your laptop will normally not start on the Pi, because the Pi's processor speaks a different language. In this course you compile on the Pi.

## Run it

```text
$ cd ~/course/code
$ g++ -std=c++20 m01-pi-bench/demos/hello_pi.cpp -o /tmp/hello_pi
$ /tmp/hello_pi
```

The first command changes folder, the second compiles, the third runs the result. Lesson 2 explains each piece. Expected on the Pi (your release number will differ):

```text
host name:    sentinel
system:       Linux 6.18.0+rpt-rpi-v8
processor:    aarch64
cores:        4
pointer size: 64 bits
```

`aarch64` is the name for 64-bit ARM, the Pi's kind of processor. If you see `armv7l` or 32 bits, you installed the 32-bit system. Write the card again with the 64-bit one.

> **Pi 4B limit:** The microSD card can be damaged if power disappears while the Pi is writing to it. Do not pull the plug to switch off. Run `sudo poweroff`, wait until the green light on the board stops blinking, then disconnect. The red light stays on as long as the board has power. Later you will write software that survives a pulled plug, because a real device gets no polite goodbye.

> **On the bench:** The Pi and its power supply. The breadboard stays in its bag.

## Check yourself

1. Your laptop shows the prompt `pi@sentinel:~ $`. Which computer runs the next command?

<details><summary>Answer</summary>The Pi. The laptop only carries your typing there and the text back. The prompt tells you: user <code>pi</code>, machine <code>sentinel</code>.</details>

2. Why does the install command need `sudo`, while running `/tmp/hello_pi` does not?

<details><summary>Answer</summary>Installing changes files that belong to the whole system, so only the administrator may do it. Running your own program changes nothing outside your account.</details>

3. What would happen if `uname` failed and the program did not check?

<details><summary>Answer</summary>No exception, no warning. The program would carry on and print the empty struct as if it were a real answer.</details>

## Recap

- The Pi runs Linux without a screen or keyboard. You work on it over SSH.
- Linux functions report failure through their return value, and it is your job to look.
- One parts list covers the course, and nothing is wired yet.

You compiled a program by copying a long command. Next you learn what each piece of that command does, and how to move around in the terminal without copying.
