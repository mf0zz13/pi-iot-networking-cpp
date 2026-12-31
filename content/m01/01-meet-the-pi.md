# Meet the Pi: a card, a first start and a first login

**Where we are.** This is the first module, so nothing is assumed except basic C++ or C#: variables, functions, loops, classes. By the end of the course you will have built a small device that measures temperature, reports it across the internet and obeys commands sent back to it. Today's problem is more modest. The board on your desk has no operating system, no screen and no keyboard, and you want to run C++ on it.

This lesson ends when the Pi answers you for the first time. The programming starts in lesson 2.

## A computer you reach through the network

A Raspberry Pi 4B is a full computer on one board, with a processor, memory and a network connection. What sets it apart from your PC is the double row of 40 metal pins along one edge. Through those pins a program can switch a light on or read a sensor.

You will not plug a screen or a keyboard into it. The device you are building will not have them either. You type on your PC, and the commands travel over your home network and run on the Pi. A computer used this way is called **headless**.

```text
 your PC                          Raspberry Pi 4B
+-------------+   home network   +-----------------+
| a terminal  | ---------------> | Linux runs your |
| window      | <--------------- | commands here   |
+-------------+   text both ways +-----------------+
```

The course calls the computer you sit at your "laptop". A desktop PC does the same job.

> **Key term — Linux:** the operating system on the Pi. Its core, the **kernel**, is the one program that controls the hardware. Every other program has to ask the kernel for what it needs. Lesson 4 is about how that asking works.

## The parts for the whole course

There is one shopping list. Everything goes on one breadboard, in one circuit, and later modules never ask for more.

| Part | Quantity | First used | What it is for |
|---|---|---|---|
| Raspberry Pi 4 Model B, any memory size | 1 | module 01 | the computer |
| Official 5 V / 3 A USB-C power supply | 1 | module 01 | steady power |
| microSD card, 16 GB or larger, and a way to write it from your laptop | 1 | module 01 | the Pi's disk |
| Network cable, if your router is near | 1 | module 01 | the easiest first connection |
| Breadboard with a − rail and at least 30 rows | 1 | module 03 | holds parts without soldering |
| Jumper wires, male-to-female, about 20 cm | 10 or more | module 03 | Pi pins to breadboard |
| Jumper wires, male-to-male, 10 cm or longer | 4 or more | module 03 | breadboard to breadboard |
| LEDs: 1 red, 1 yellow, 1 green | 3 | module 03 | error, busy, healthy |
| 330 Ω resistors with wire legs | 3 | module 03 | protect the LEDs and the Pi |
| Push button with four legs, 6 × 6 mm | 1 | module 03 | user input |
| TMP102 temperature breakout board, pins already soldered, address `0x48` | 1 | module 05 | the real sensor |

**Before you order,** compare the product page with this table. Four of the parts are sold in kinds that don't suit our circuit:

| Part | What the page must show |
|---|---|
| Breadboard | Numbered rows, up to 30 or higher. Columns a to e and f to j, with a gap between them. A long line of holes marked − beside column a: that is the **− rail**. Boards with 400 or 830 holes usually have all this. A mini board with 170 holes has too few rows and no rail. |
| Push button | Four legs that go into holes ("through-hole", not "SMD"). It has to stand across the gap, with two legs on each side. |
| LEDs | Two legs, one longer than the other, and a forward voltage of about 2 V. A "pure green" LED with about 3 V works, but stays dim. |
| TMP102 | Made for 3.3 V, with pins that fit a breadboard, in one row or in two. The description says that the address is `0x48` as delivered, or that `ADD0` is joined to GND, which means the same. If it gives another address, or none, choose another board. |

The address is the number by which the Pi will call the sensor. You check it once more in module 05, lesson 3, before you wire anything.

If the TMP102 is late or missing, keep going. The course falls back to the temperature sensor inside the Pi's own processor, which is also the one you use in this module.

> **Safety:** **Nothing is wired in this module.** Leave the breadboard and the loose parts in their bag, and keep metal objects away from the 40 pins while the Pi has power. Its pins work at 3.3 volts, and a wire that touches a 5-volt pin and a signal pin together can destroy the processor. Module 03 teaches safe wiring.

## Put Linux on the card

The Pi has no built-in disk. It starts from the microSD card, so you prepare the card on your laptop. **This erases the card.**

Download **Raspberry Pi Imager** from `raspberrypi.com/software`, install it and start it. It leads you through the steps that it lists at the left edge. These names are from version 2.0; other versions may word them a little differently.

1. **Device:** Raspberry Pi 4.
2. **OS:** open **Raspberry Pi OS (other)**, further down the list. In it, choose **Raspberry Pi OS Lite (64-bit)**. There is also a "Legacy" Lite. That one is older; leave it. "Lite" means no desktop. You would never see it, so don't spend memory on it.
3. **Storage:** your microSD card. Compare the name and the size with the card in your hand before you go on.
4. **Customisation:** several short pages, listed in the table below. They replace the screen and keyboard you don't have, so don't skip them.
5. **Writing:** confirm that the card may be erased, and wait until the check after the writing has finished too. Then take the card out.

| Customisation page | Enter | Why |
|---|---|---|
| Hostname | `sentinel` | the Pi's name on your network |
| Localisation | your country's capital, then check the time zone | correct local time, and the Wi-Fi rules of your country |
| User | name `pi`, and a password you choose | your account on the Pi |
| Wi-Fi | your network's name and password | leave it empty if you use a cable |
| Remote access | SSH on, with password | without it you cannot log in |

Leave everything else switched off, including "passwordless sudo" and Raspberry Pi Connect. Write the password down now. Nobody can look it up later, and you need it in five minutes.

> **Common mistake:** Skipping the customisation. The Pi then starts normally, but with no user, no Wi-Fi and no remote login, and from outside it looks dead. Write the card again; nothing is broken.

## The first start

1. Put the card into its slot. The slot is on the underside of the Pi, at the short side opposite the USB sockets. The contacts go in first and face the board.
2. Plug in the network cable, if you use one. Its socket is beside the two USB blocks.
3. Connect the power supply to the USB-C socket, near the corner beside the card. The two smaller sockets next to it are for screens and stay empty. There is no switch.

```visual
file: pi-board.svg
caption: The Pi 4B from above. Blue is what you use today.
text: The board from above, with the double row of 40 pins along the upper long side. They are marked in red: keep metal away, because nothing is wired in this module.
  At the left short side the card sits on the underside of the board. In the corner below it are two small lights. The red one says that power is there, the green one that the card is in use.
  Along the lower long side, from the left, come the USB-C socket for power and two smaller sockets for screens, which stay empty. At the right short side are the network socket, next to the pins, and two USB blocks. The processor is on the board below the pins.
  A second drawing shows the card slot from the side. The slot is under the board. The card goes in with its contacts first, and the contacts face the board.
  The drawing is simplified and does not show every part.
```

Two small lights sit in the corner between the card and the USB-C socket. The red one means "I have power". The green one flickers whenever the card is used, so flickering is a good sign. Give the first start five minutes. The system sets itself up and may restart once on its own.

If the green light never flickers, the Pi probably finds no system on the card. Take the power away and push the card in again. If that does not help, write it again.

## Log in with SSH

**SSH** gives you a command line on another computer, over an encrypted connection. Open a terminal on your laptop: **Terminal** or **PowerShell** on Windows, **Terminal** on macOS or Linux. Type this line and press Enter:

```sh
ssh pi@sentinel.local
```

Read it as "user `pi`, on the machine called `sentinel`, on my local network". The first time, SSH does not know this machine and asks. Here is such a question, recorded on our Pi. Yours shows other names, another address and another fingerprint:

```text
The authenticity of host 'localhost (::1)' can't be established.
ED25519 key fingerprint is SHA256:bTEvqGniQ2kkEuT/PftcLRCEAN…
This key is not known by any other names.
Are you sure you want to continue connecting
(yes/no/[fingerprint])? yes
```

The fingerprint identifies the machine that answered. This first time your laptop has nothing to compare it with, so you decide. Type the whole word `yes` if both of these are true: you are in your own home network, and you have just started this Pi with a new card. Otherwise type `no`. SSH notes the fingerprint, compares it at every later login, and warns you if it changes.

Then it wants the password you chose in Imager. **Nothing appears while you type it**, not even dots. That is normal. Type it and press Enter.

After a few lines of welcome text you should see this. Expected on the Pi:

```text
pi@sentinel:~ $
```

This is the **prompt**. It names the user, the machine and the folder you are in, and it means "ready". You are on the Pi.

If something else happens, look for its message here:

| You see | What it means, and what to do |
|---|---|
| `Could not resolve hostname` | The name was not found. Wait two minutes and try again. Then look for `sentinel` in your router's list of devices and use its address in place of the name: `ssh pi@` and the address. SSH asks about the fingerprint again, because the address is new to it. |
| `Connection timed out` or `No route to host` | Nobody answers at that address. Is the Pi on, and in the same network as your laptop? A guest Wi-Fi often keeps devices apart. |
| `Connection refused` | The Pi is there, but SSH is not. Wait two minutes. If it stays, remote access was off: write the card again. |
| `Permission denied, please try again.` | Wrong password, or not the user `pi`. You may try again at once. |
| `REMOTE HOST IDENTIFICATION HAS CHANGED` | Another fingerprint than last time. Read the next paragraph before you do anything. |

**When the fingerprint has changed,** ask yourself why. If you have written the card again since the last login, it is a new system with a new fingerprint, and the warning is expected. Remove the old note on your laptop with `ssh-keygen -R sentinel.local`, and log in again. If you log in by address, put the address there in place of the name. If you have **not** written the card again, stop, and don't type your password: another machine may be answering. Often the router has given the Pi's old address to another device. Look in its list, and go on only when you know which machine it is.

If the Pi is not found over Wi-Fi at all, connect it to the router with a cable. If that works, the Wi-Fi name or password on the card was probably wrong.

## Your first commands

A command is a line of text and Enter. Try these, one at a time:

```sh
hostname
```

```sh
uname -m
```

```sh
dpkg --print-architecture
```

```sh
uptime -p
```

`hostname` prints the machine's name. It must say `sentinel`, not the name of your laptop. `uname -m` prints the kind of processor. It must say `aarch64`, which is 64-bit ARM. `dpkg --print-architecture` prints the kind of programs that this system is made of, and it must say `arm64`. You need both answers, because a 32-bit system can run on a 64-bit kernel, and then `uname -m` still says `aarch64`. If you see `armv7l` or `armhf`, you installed the 32-bit system: write the card again with the 64-bit one now, before you install anything. `uptime -p` says how long the Pi has been running.

**How to read the boxes in this course.** A box labelled "Shell" holds only commands. Type them, or use its Copy button. In a terminal you usually paste with a right click or Ctrl-Shift-V, not with Ctrl-V. A box that shows a prompt is a recorded session: you type what comes after the `$`, and the rest is the Pi's answer. Where a command is long, the prompt is shortened to `$`. From here on, everything runs on the Pi unless the text says "on your laptop".

The sessions in this module were recorded on a Raspberry Pi 4B with the system you have just installed. Process numbers, addresses, times and temperatures will be different on yours.

## Leave, and switch off

`exit` ends the connection. The Pi keeps running, and you can log in again at any time.

To switch it off, log in and run:

```sh
sudo poweroff
```

It asks for your password, because this command concerns the whole machine. Lesson 2 explains `sudo`. Your connection closes. Wait until the green light has stopped blinking for good, then take the power away. The red light stays on as long as there is power. To start again, connect the power.

> **Pi 4B limit:** The microSD card can be damaged if power disappears while the Pi is writing to it, so don't pull the plug to switch off. Later you will write software that survives a pulled plug, because a real device gets no polite goodbye.

> **On the bench:** Today that is only the Pi, its power supply and perhaps a network cable. The breadboard stays in its bag.

## Check yourself

1. Your laptop shows the prompt `pi@sentinel:~ $`. Which computer runs the next command?

<details><summary>Answer</summary>The Pi. The laptop only carries your typing there and the text back. The prompt tells you: user <code>pi</code>, machine <code>sentinel</code>.</details>

2. You type your password and see nothing at all. What is wrong?

<details><summary>Answer</summary>Nothing. SSH hides even the length of a password. Finish typing and press Enter.</details>

3. Yesterday `ssh` said `Could not resolve hostname`. Today it says `Connection refused`. Is that progress?

<details><summary>Answer</summary>Yes. The name was found and a machine answered; only its SSH service did not. Before, the machine was not even found.</details>

## Recap

- The Pi starts from the card, and Imager's customisation pages replace screen and keyboard.
- `ssh pi@sentinel.local` opens a command line on the Pi. The prompt tells you where you are.
- Shut it down with `sudo poweroff` before you take the power away.

You have a Linux machine that obeys you. It lacks some of the tools and all of the course files. You fetch both in the next lesson, and then the Pi runs its first program.
