# Through the tunnel

**Where we are.** Lesson 5 left you with two choices. With 127.0.0.1 your laptop can't get in, and with 0.0.0.0 the whole network can. But there is a door on your Pi that lets in only those who can log in, and you have been using it since the first day: SSH. This lesson sends your visitor through it.

## The porter with the key

A block of flats has a porter who knows you. He opens the front door for you, walks with you to a room inside, and knocks there. For the people in that room you came from inside the house. They have never seen the street.

SSH can do that for a network connection:

```text
 laptop                                 Pi
 nc 127.0.0.1 5050
      |                          who_can_knock
      v                          127.0.0.1:5050
 +---------+                     +--------+  ^
 |   ssh   | ==================> |  sshd  |--+
 +---------+  encrypted, port 22 +--------+
```

> **Key term — SSH tunnel:** `ssh` listens at a port on your laptop. Whatever comes in there travels through the encrypted connection to the Pi. There the other end of SSH makes an ordinary call to the address that you have named.

The command, on the laptop:

```text
ssh -N -L 5050:127.0.0.1:5050 pi@sentinel.local
```

| Part | Means |
|---|---|
| `-L 5050:` | listen at port 5050 **on the laptop** |
| `127.0.0.1:5050` | and call this address, **as seen from the Pi** |
| `-N` | no shell this time, only the tunnel |

It asks for your password or uses your key, as always, and then it seems to do nothing. The tunnel stands as long as the command runs. Ctrl-C takes it down.

## See it in C++

There is no new program, and that is the point. `who_can_knock` doesn't have to know anything about SSH. What it needs is a careful habit in the way it starts. Here is that habit in one line, from the server that you will build in the lab:

```cpp
const std::string bind_address = argc > 2 ? argv[2] : "127.0.0.1";   // open for all only on request
```

Without that argument the door is open for the Pi only. Whoever wants more has to write it down, and can't do so by accident. With the tunnel you rarely need more.

The programs of this module take the address at different places, so look twice before you type:

| Program | Without an address | Open for all |
|---|---|---|
| `who_can_knock ADDRESS PORT` | doesn't start | `who_can_knock 0.0.0.0 5050` |
| `temp_desk [ADDRESS PORT]`, tutorial | 127.0.0.1, port 5080 | `temp_desk 0.0.0.0 5080` |
| `lab_led_server [PORT [ADDRESS]]`, lab | 127.0.0.1, port 5050 | `lab_led_server 5050 0.0.0.0` |

## Run it

(Without a laptop, only read this run. The tutorial and the lab have a way for the Pi alone.)

On the Pi, with the narrow address:

```text
pi@sentinel:~/course/code $ ./build/m08/who_can_knock 127.0.0.1 5050
open at 127.0.0.1:5050
```

In a first window on the laptop, the direct way, and then the tunnel:

```text
laptop $ nc -d -v 192.168.1.50 5050
nc: connect to 192.168.1.50 port 5050 (tcp) failed: Connection refused
laptop $ ssh -N -L 5050:127.0.0.1:5050 pi@sentinel.local
```

In a second window on the laptop, call the **laptop**:

```text
laptop $ nc -d 127.0.0.1 5050
I see you as 127.0.0.1:36048
```

The greeting comes from the Pi. And the Pi says:

```text
127.0.0.1:36048 has dialled 127.0.0.1:5050
```

(We made this run in the practice network, with an SSH server of our own there.)

If the laptop says that port 5050 is in use, take another number for its end: `-L 6050:127.0.0.1:5050`, and then `nc -d 127.0.0.1 6050`. The two numbers don't have to be the same. On Windows, `ssh` works like this in PowerShell, and `ncat 127.0.0.1 5050` takes the place of `nc`.

## What your server sees

Look at that last line again. The visitor sat at the laptop, and your server has noted `127.0.0.1`. It can't know any better. It was SSH that called, from inside the house.

So the address of a visitor is weak evidence in both directions. In lesson 5 it didn't tell you *who* was calling. Here it doesn't even tell you *where from*.

> **Common mistake:** A rule such as "calls from 127.0.0.1 are from me, so they may do everything". Everybody who has an account on the Pi can use a tunnel, and every program that runs on the Pi can call without one. The near end is open as well: while your tunnel stands, every program on the laptop can go through it. An address is no password.

> **Pi 4B limit:** SSH encrypts every byte, and the Pi 4B's processor has no special instructions for AES, the most common cipher. For commands and readings you will never notice. If you push large files through a tunnel, watch `top`: one core does the work.

> **On the bench:** Build the tunnel from your laptop, and list the open ports on both machines: `ss -tln` on the Pi and on a Linux laptop, `netstat -an` on Windows or a Mac. On which one do you find port 5050 at which address? Then take the tunnel down with Ctrl-C and call again. At the end stop `who_can_knock` on the Pi, too.

## Check yourself

1. In `-L 6050:127.0.0.1:5050`, whose 127.0.0.1 is that?

<details><summary>Answer</summary>The Pi's. The address is used at the far end of the tunnel. 6050 is the port at the near end, on the laptop.</details>

2. Which program on the Pi has an open port to the network while you use the tunnel?

<details><summary>Answer</summary>Only the SSH server, on port 22, as always. Your own server is still bound to 127.0.0.1.</details>

3. Your finished device has to talk to a server on the internet. Would you build that with a tunnel?

<details><summary>Answer</summary>No. A tunnel is a tool for you, at your desk. It needs somebody who starts it and an account on the other machine. For a device, the encryption belongs into the program itself. That is module 16.</details>

## Recap

- `ssh -N -L PORT:127.0.0.1:PORT pi@…` brings a port of the Pi to your laptop. The way between the two is encrypted, and only somebody who can log in to the Pi can build it.
- The server stays bound to 127.0.0.1, and that is a good default for every server.
- The visitor's address proves neither who they are nor where they sit.

Now you know who can come. You don't know yet how they behave. The next visitor is rude.
