# Only what it needs

**Where we are.** The service from lesson 2 starts by itself, comes back after a crash and cannot hang unnoticed. It is also connected to the internet, and it reads bytes that strangers send. You have checked those bytes carefully since module 09. Now assume that one check is wrong anyway.

## Plan for the day it goes wrong

A cleaner for your office needs a key. You could hand out the master key, which also opens the safe and the server room. Or you give out a key for the hall and the kitchen. The second key doesn't stop the cleaner from being robbed. It decides what the robber gets.

> **Key term — least privilege:** a program gets the rights that it needs for its work, and no others.

This is a second wall, not a replacement for the first. Correct parsing keeps attackers out. Least privilege limits the damage when one gets in.

What does Sentinel need? The answer is short enough for a table, and the table is the design:

| Needs | Does not need |
|---|---|
| `/dev/gpiochip0`, `/dev/i2c-1` | any other device, such as the raw SD card |
| to write its spool | to write anything else |
| to read its configuration and the CPU temperature | your home folder, the password file |
| TCP, UDP, the socket to systemd | raw packets, Bluetooth |
| the rights of an ordinary user | to become root, load drivers, set the clock |

## How a unit file takes rights away

The kernel can do all of this, and one line per item is enough to ask for it. In module 18 you met capabilities, the pieces of root's power. In module 19 you met network namespaces, where a process sees its own private set of interfaces. systemd uses capabilities here, and a relative of the second idea: a **mount namespace**. The process gets its own view of the file tree, in which some parts are read-only or empty. Nothing on the disk changes.

```text
      the real files              what the service sees

  /usr, /etc, /opt        --->    the same, read-only
  /var/lib/sentinel       --->    the same, WRITABLE
  /home, /root            --->    empty, no entry
  /tmp, /var/tmp          --->    fresh and private
  /dev/gpiochip0, i2c-1   --->    usable
  /dev/mmcblk0 (SD card)  --->    refused
```

The lines for that, in groups:

```ini
# Files: everything is read-only except /var/lib/sentinel and a private /tmp
StateDirectory=sentinel
ProtectSystem=strict
ProtectHome=yes
PrivateTmp=yes

# Hardware: these two devices and nothing else
DevicePolicy=closed
DeviceAllow=/dev/gpiochip0 rw
DeviceAllow=/dev/i2c-1 rw

# Rights: none beyond those of an ordinary user, and no way to gain any
NoNewPrivileges=yes
CapabilityBoundingSet=

# Kernel: ordinary system calls, ordinary sockets
RestrictAddressFamilies=AF_INET AF_INET6 AF_UNIX
SystemCallFilter=@system-service
SystemCallFilter=~@privileged @resources
```

- `StateDirectory=sentinel` creates `/var/lib/sentinel`, gives it to the service's user, and passes the path in the variable `STATE_DIRECTORY`. That is where the spool belongs.
- `ProtectSystem=strict` makes the whole file tree read-only for this process. The state directory is the exception.
- `DevicePolicy=closed` closes `/dev`, apart from harmless entries such as `/dev/null`. Each `DeviceAllow=` opens one device again. The group must allow it **as well**. Both checks have to say yes.
- `NoNewPrivileges=yes` means that no program started from here can gain rights. `sudo` stops working inside the service.
- `CapabilityBoundingSet=` with nothing behind it is an empty list: no capabilities at all, ever.
- `RestrictAddressFamilies=` lists the kinds of socket. `AF_UNIX` has to be there, or `sd_notify` could not reach systemd.
- `SystemCallFilter=` lists the system calls. `@system-service` is a ready-made set of about what an ordinary service uses, and `~` removes from it. A process that calls anything else is killed on the spot.

> **Common mistake:** Using `PrivateDevices=yes`, which many guides recommend. It gives the service a `/dev` of its own that contains no real hardware, so your pins are missing. A `DeviceAllow=` line doesn't bring them back, because there is no file left to open. For a program that uses hardware, `DevicePolicy=closed` with a short list is the right tool.

The complete file has a few more lines of the same kind. It is `m21-shipping/units/sentinel.service`, and each block has a comment.

> **Pi 4B limit:** Permission works per device file, not per pin. Whoever may open `/dev/gpiochip0` may use every free pin on it, and whoever may open `/dev/i2c-1` may talk to every chip on that bus. The Pi cannot give a program "GPIO17 only". So don't put two programs that distrust each other on one board.

## See it in C++

`demos/what_can_i_touch.cpp` tries both columns of the table:

```cpp
// Tries things that Sentinel needs, and things that it should never do.
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <iostream>
#include <string>

#include "nk/unique_fd.hpp"

void report(const std::string& what, bool worked) {
  const int error = errno;   // save it: printing may change it
  std::cout << (worked ? "yes  " : "no   ") << what;
  if (!worked) std::cout << "  (" << std::strerror(error) << ")";
  std::cout << "\n";
}

void try_open(const std::string& what, const std::string& path, int flags) {
  const nk::UniqueFd fd(::open(path.c_str(), flags | O_CLOEXEC, 0600));
  report(what + " " + path, static_cast<bool>(fd));
}

int main() {
  std::cout << "user " << ::getuid() << "\n-- needed --\n";
  try_open("use", "/dev/gpiochip0", O_RDWR);
  try_open("use", "/dev/i2c-1", O_RDWR);
  try_open("read", "/sys/class/thermal/thermal_zone0/temp", O_RDONLY);
  const nk::UniqueFd tcp(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
  report("open a TCP socket", static_cast<bool>(tcp));
  std::cout << "-- not needed --\n";
  try_open("read", "/etc/shadow", O_RDONLY);
  try_open("read the folder", "/home/pi", O_RDONLY);
  try_open("read the raw SD card", "/dev/mmcblk0", O_RDONLY);
  try_open("write", "/etc/m21-test", O_WRONLY | O_CREAT);
  try_open("write", "/var/tmp/m21-test", O_WRONLY | O_CREAT);
  const nk::UniqueFd raw(::socket(AF_PACKET, SOCK_RAW | SOCK_CLOEXEC, 0));
  report("open a raw packet socket", static_cast<bool>(raw));
  ::unlink("/etc/m21-test");
  ::unlink("/var/tmp/m21-test");
}
```

The program asks for nothing special. It opens things and prints the answer. All the difference comes from who starts it, and how. That is the point: the walls stand outside the program, so a bug inside cannot take them down.

## Run it

First as root, the way too many devices ship. Expected on the Pi:

```text
pi@sentinel:~/course/code $ sudo ./build/m21/what_can_i_touch
user 0
-- needed --
yes  use /dev/gpiochip0
yes  use /dev/i2c-1
yes  read /sys/class/thermal/thermal_zone0/temp
yes  open a TCP socket
-- not needed --
yes  read /etc/shadow
yes  read the folder /home/pi
yes  read the raw SD card /dev/mmcblk0
yes  write /etc/m21-test
yes  write /var/tmp/m21-test
yes  open a raw packet socket
```

Whoever takes over this process owns the Pi. Now as the user `sentinel` from lesson 1, inside the walls. The program must live outside `/home`, because the service cannot see your home folder. `--pipe` connects the output to your terminal:

```text
$ sudo cp build/m21/what_can_i_touch /usr/local/bin/
$ sudo systemd-run --pipe --wait --quiet --uid=sentinel \
    -p "SupplementaryGroups=gpio i2c" \
    -p ProtectSystem=strict -p ProtectHome=yes -p PrivateTmp=yes \
    -p DevicePolicy=closed \
    -p "DeviceAllow=/dev/gpiochip0 rw" -p "DeviceAllow=/dev/i2c-1 rw" \
    -p "RestrictAddressFamilies=AF_INET AF_INET6 AF_UNIX" \
    /usr/local/bin/what_can_i_touch
```

Expected on the Pi (your user number will differ):

```text
user 996
-- needed --
yes  use /dev/gpiochip0
yes  use /dev/i2c-1
yes  read /sys/class/thermal/thermal_zone0/temp
yes  open a TCP socket
-- not needed --
no   read /etc/shadow  (Permission denied)
no   read the folder /home/pi  (Permission denied)
no   read the raw SD card /dev/mmcblk0  (Permission denied)
no   write /etc/m21-test  (Read-only file system)
yes  write /var/tmp/m21-test
no   open a raw packet socket  (Address family not supported by protocol)
```

Four times yes, then no after no. The one "yes" at the bottom is `/var/tmp`, and it is a private folder that disappears with the service. Look for the file afterwards: it is not in the real `/var/tmp`.

Two of the reasons are worth a second look. "Read-only file system" and "Address family not supported" are not about permissions, although it was a unit setting that said no. When a service fails with an odd error that you can't reproduce in your terminal, think of the walls first.

## A second opinion

systemd can grade a unit. It adds up what an attacker could still do, from 0 (locked away) to 10 (root with everything):

```text
$ systemd-analyze verify /etc/systemd/system/sentinel.service
$ systemd-analyze security sentinel.service | tail -1
→ Overall exposure level for sentinel.service: 1.5 OK :-)
```

`verify` prints nothing when it finds no mistakes. It knows misspelled settings and missing programs. These are the grades as the file grows:

| Unit contains | Exposure |
|---|---|
| only `ExecStart=`, so it runs as root | 9.4 |
| + own user and groups | 9.0 |
| + files | 8.5 |
| + hardware | 8.4 |
| + rights | 4.7 |
| + kernel | 1.5 |

Another version of systemd may differ by a few tenths. Don't chase 0. The rest is what the device exists for: the network, two devices, a shared file system. The grade also knows nothing about your program. It counts settings. A unit with a good grade and a password in its log is still a bad unit.

Add the lines block by block, and restart after each. If the service breaks, you know which block did it, and `journalctl -u` usually shows the refused step.

> **On the bench:** Delete the `DeviceAllow=/dev/gpiochip0` part from the long command and run it again. The group is still `gpio`, and the answer is now "Operation not permitted". Two locks, and one of them is enough to keep you out. The message tells you which one: "Permission denied" comes from the owner and group of the file, "Operation not permitted" from the device policy.

## Check yourself

1. The service is in the group `i2c`, but it has `DevicePolicy=closed` and no `DeviceAllow=` line. Can it read the TMP102?

<details><summary>Answer</summary>No. The file permissions say yes and the device policy says no. Both must agree.</details>

2. Your service wants to store a file in `/var/log/sentinel.txt` and gets "Read-only file system". What is the better cure than removing `ProtectSystem=strict`?

<details><summary>Answer</summary>Write to the state directory, whose path is in <code>STATE_DIRECTORY</code>. For log lines, use standard error and let the journal store them.</details>

3. An attacker controls the fully walled-in service. What can they still do?

<details><summary>Answer</summary>Everything that Sentinel can: switch pins, read the sensor, use its credentials, talk to your network and the internet. The walls limit the damage. They don't undo the break-in.</details>

## Recap

- Write down what the program needs. Everything else gets a line in the unit that takes it away.
- For hardware, use `DevicePolicy=closed` plus `DeviceAllow=`, and remember the groups.
- `systemd-analyze verify` finds mistakes, `systemd-analyze security` finds open doors.

The service cannot change its own program file any more, and neither can an attacker inside it. But one day you must change it, from far away. How does the device know that it is you?
