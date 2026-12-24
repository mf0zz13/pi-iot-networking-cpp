# A program that nobody has to start

**Where we are.** In module 20 you gave the device a memory: a configuration file, a state machine, and a spool that survives a pulled plug. But it still lives in your SSH window. You start it by typing, and when you log out it may die with the window. After a power cut nobody types anything. This module turns the program into a product.

## Somebody has to be the first

When the Pi starts, the kernel launches exactly one program. It has process number 1, and it starts all the others: networking, SSH, the clock. On Raspberry Pi OS this program is **systemd**.

Think of a building with a caretaker. The caretaker arrives before anybody else and leaves last. You don't stand next to the heating all day. You leave a card in the caretaker's box: what to switch on, who may touch it, what to do if it stops. Your program needs such a card.

> **Key term — unit:** a small text file that tells systemd about one thing it looks after. A unit whose name ends in `.service` describes a program that runs in the background, also called a **service** or daemon.

## The smallest useful card

```ini
[Unit]
Description=Sentinel sensor node

[Service]
ExecStart=/opt/sentinel/current/sentinel
User=sentinel
SupplementaryGroups=gpio i2c

[Install]
WantedBy=multi-user.target
```

| Line | Meaning |
|---|---|
| `Description=` | the name that people see in listings |
| `ExecStart=` | the program, with its full path. No shell is involved, so no `~`, no pipes |
| `User=` | the account it runs as. Without this line it runs as root |
| `SupplementaryGroups=` | extra groups for this process only |
| `WantedBy=` | when to start it. `multi-user.target` is the point where a normal boot is finished |

Your own units belong in `/etc/systemd/system/`. The units that come with the system are elsewhere, and you leave those alone.

You talk to the caretaker with `systemctl`:

| Command | Effect |
|---|---|
| `sudo systemctl daemon-reload` | read the unit files again. Needed after every edit |
| `sudo systemctl start NAME` | start it now |
| `sudo systemctl stop NAME` | send SIGTERM, wait, and use force if that is ignored |
| `sudo systemctl enable NAME` | start it at every boot, but not now |
| `systemctl status NAME` | how is it doing? With the last log lines |

> **Common mistake:** `enable` does not start anything, and `start` does not survive a reboot. You usually want both: `sudo systemctl enable --now NAME`.

`stop` sends the signal that you learned to catch with `signalfd` in module 14. If your program ignores it, systemd waits 90 seconds and then uses SIGKILL. All that work on graceful shutdown was for this caller.

## Users and groups: who may touch the pins

Every process runs as some user, and every file belongs to a user and a group. The pins are files as well:

```text
/dev/gpiochip0   owner root   group gpio   rw-rw----
/dev/i2c-1       owner root   group i2c    rw-rw----
                                           |  |  |
                                   owner --+  |  +-- others:
                                      group --+      nothing
```

Members of the group `gpio` may open the pins. That is why your user `pi` could blink LEDs in module 03 without `sudo`: Raspberry Pi OS put `pi` into both groups. A program that needs two devices needs two groups. It does not need root.

For the device we create an account that no person ever uses:

```text
$ sudo useradd --system --no-create-home \
       --shell /usr/sbin/nologin sentinel
```

It has no password, no home folder and no login. If somebody takes over the program, they get this account and not yours. Lesson 3 goes further in that direction.

## The journal

A service has no terminal. Where does its output go? systemd connects standard output and standard error to a collector, the **journal**. It adds the time, the service and the process number to each line. So your program needs no log file, no time stamps and no code for deleting old logs.

One thing only your program knows: how important a line is. It can say so with a number in angle brackets at the start of the line. The journal removes the marker and stores the number.

| Marker | Level | Use it for |
|---|---|---|
| `<3>` | error | something is broken and needs a person |
| `<4>` | warning | unusual, and the device copes |
| `<6>` | info | normal milestones: started, connected |
| `<7>` | debug | details, for the days when you search a bug |

Smaller numbers are worse. The numbers come from an old Unix logging system and are the same everywhere.

> **Pi 4B limit:** Raspberry Pi OS normally keeps the journal in memory, to spare the microSD card. After a reboot the old lines are gone. `systemd-analyze cat-config systemd/journald.conf | grep Storage` shows the setting. Keep it that way, and send what matters off the device as telemetry. A log that is written every second is the best way to wear out a card.

## See it in C++

`demos/log_levels.cpp`:

```cpp
// What a service has to do to log: write lines to standard error. A number in front is the level.
#include <unistd.h>

#include <cstdlib>
#include <iostream>
#include <string>

int main() {
  // systemd sets this variable when standard error goes to the journal.
  const bool journal = std::getenv("JOURNAL_STREAM") != nullptr;
  const auto say = [&](int level, const std::string& message) {
    if (journal) std::cerr << "<" << level << ">";
    std::cerr << message << "\n";
  };
  say(6, "log_levels started as user number " + std::to_string(::getuid()));
  say(7, "sensor answered after 2 ms");
  say(4, "broker did not answer, trying again");
  say(3, "cannot read the configuration, giving up");
  return 1;
}
```

- There is no logging library and no connection to anything. Logging is writing a line to descriptor 2, which has the name `STDERR_FILENO` in `<unistd.h>`.
- `std::getenv` looks up an **environment variable**, a named text that a process receives from whoever started it. systemd sets `JOURNAL_STREAM` when the output goes to the journal. In your terminal it is missing, so you see no markers there.
- `return 1` is the exit code from module 01. systemd reads it. 0 means finished, anything else means failed.

There is one trap that the demo ignores. What if a message contains a newline, because part of it came from the network? Then a stranger can write a second line into your log, and that line may start with `<3>` and look like yours. In the lab you will replace newlines by spaces.

A second trap comes with threads. The demo sends marker, text and newline to `std::cerr` one after the other, and each piece can become a `write()` of its own. If two threads log at the same moment, their pieces mix. So `nk::log` builds the whole line in a string first and hands it over with a single `write()`.

## Run it

```text
pi@sentinel:~/course/code $ cmake -S m21-shipping -B build/m21
pi@sentinel:~/course/code $ cmake --build build/m21 -j2
pi@sentinel:~/course/code $ ./build/m21/log_levels
log_levels started as user number 1000
sensor answered after 2 ms
broker did not answer, trying again
cannot read the configuration, giving up
```

Now let systemd run it. `systemd-run` makes a temporary unit, so you need no file yet:

```text
$ sudo systemd-run --unit=levels --uid=pi $PWD/build/m21/log_levels
Running as unit: levels.service; invocation ID: 85934fc2ac3242edbc9a5b1c2b48f130
$ journalctl -u levels -o cat
Started levels.service - /home/pi/course/code/build/m21/log_levels.
log_levels started as user number 1000
sensor answered after 2 ms
broker did not answer, trying again
cannot read the configuration, giving up
levels.service: Main process exited, code=exited, status=1/FAILURE
levels.service: Failed with result 'exit-code'.
```

`-u` picks one unit, and `-o cat` hides the time and host at the start of each line. Now ask only for warnings and worse:

```text
$ journalctl -u levels -p warning -o cat
broker did not answer, trying again
cannot read the configuration, giving up
levels.service: Failed with result 'exit-code'.
```

The markers did their work. systemd noted the failure, but it did not start the program again. Nobody told it to. Clean up with `sudo systemctl reset-failed levels`.

> **On the bench:** Run `journalctl -f` in a second SSH window. It follows the journal live. Then unplug and replug the Ethernet cable, or log in once more. You are reading what every service on your Pi has to say.

## Check yourself

1. You edited the unit file and typed `sudo systemctl restart sentinel`, but the old settings are still in use. What is missing?

<details><summary>Answer</summary><code>sudo systemctl daemon-reload</code>. systemd works with the copy it read earlier until you tell it to read the files again.</details>

2. The service runs as `sentinel` and logs "open /dev/i2c-1: Permission denied". Your own user can read the sensor. What do you change?

<details><summary>Answer</summary>Give the service the group <code>i2c</code> with <code>SupplementaryGroups=</code>. Removing <code>User=</code> would work too, and would run everything as root for the sake of one device.</details>

3. Which lines does `journalctl -p 4` show?

<details><summary>Answer</summary>Level 4 and everything more serious: 4, 3 and below. Info (6) and debug (7) are left out.</details>

## Recap

- A unit file tells systemd what to start, as whom and when. `enable` is for the next boot, `start` is for now.
- Access to `/dev/gpiochip0` and `/dev/i2c-1` comes from two groups, not from root.
- Logging is one line on standard error. A marker such as `<4>` gives its level.

systemd noticed that the program ended. It cannot see a program that is still there but does nothing. That is the next lesson.
