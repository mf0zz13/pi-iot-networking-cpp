# Tutorial: a service that comes back

You are going to turn a program into a service on your own Pi. You will freeze it with the button and watch systemd bring it back, put walls around it, and pull the plug at the end. The lab then builds the updater for exactly this service, so keep what you install here.

You need the circuit from module 03 (button on GPIO23, yellow LED on GPIO27, green LED on GPIO22), the TMP102 if you have it, two SSH windows and about 45 minutes. `sudo` is needed for everything below `/etc` and `/opt`, because those belong to the system.

**No breadboard at hand?** Put `NK_SIM=1` in front of the program in step 1, and add the line `Environment=NK_SIM=1` below `[Service]` in the later steps. The LED changes appear as text, and `sudo systemctl kill -s USR1 sentinel` plays the button. The logs below were recorded that way, on a PC, without the LED lines.

## Step 1: A program worth watching

**Goal:** a small device program with an event loop. Green blinks as long as the loop turns.

```text
pi@sentinel:~ $ mkdir -p ~/bench && cd ~/bench
pi@sentinel:~/bench $ nano mini_sentinel.cpp
```

```cpp
// A small device program that will become a service. The button makes it freeze.
#include <sys/epoll.h>
#include <unistd.h>

#include <chrono>
#include <csignal>
#include <filesystem>
#include <sstream>
#include <string>

#include "nk/bench.hpp"
#include "nk/event_loop.hpp"
#include "nk/log.hpp"
#include "nk/signals.hpp"
#include "nk/timer.hpp"

using namespace std::chrono_literals;
using nk::log;
using nk::LogLevel;

// The folder this program was started from: /opt/sentinel/releases/1.0.0/sentinel -> "1.0.0".
std::string version() {
  return std::filesystem::read_symlink("/proc/self/exe").parent_path().filename().string();
}

// A bug to practise on. The process stays alive, but its loop never turns again.
[[noreturn]] void freeze() {
  log(LogLevel::Warning, "freezing on purpose");
  while (true) ::pause();
}

int run() {
  nk::SignalFd signals({SIGTERM, SIGINT, SIGUSR1});
  nk::Bench bench = nk::open_bench();
  bench.red->set(false);
  bench.yellow->set(true);   // busy starting

  const auto report = [&] {
    const nk::Reading reading = bench.temperature->read();
    std::ostringstream text;
    text << reading.metric << " " << reading.value << " " << reading.unit;
    log(LogLevel::Info, text.str());
  };
  log(LogLevel::Info, "version " + version());
  report();   // if the sensor is dead, fail now, before we claim to be ready

  nk::EventLoop loop;
  loop.add(signals.fd(), EPOLLIN, [&](std::uint32_t) {
    const auto signal = signals.read_signal();
    if (signal == SIGUSR1) freeze();   // for a bench without a button
    if (signal) loop.stop();
  });
  loop.add(bench.button->fd(), EPOLLIN, [&](std::uint32_t) {
    const auto event = bench.button->read_event();
    if (event && event->pressed) freeze();
  });

  nk::TimerFd blink, sample;
  bool lit = false;
  loop.add(blink.fd(), EPOLLIN, [&](std::uint32_t) {
    blink.acknowledge();
    lit = !lit;
    if (!bench.simulated) bench.green->set(lit);   // a simulated LED would fill the log
  });
  blink.arm(500ms, 500ms);
  loop.add(sample.fd(), EPOLLIN, [&](std::uint32_t) {
    sample.acknowledge();
    report();
  });
  sample.arm(60s, 60s);

  bench.yellow->set(false);
  loop.run();

  log(LogLevel::Info, "stopping");
  bench.green->set(false);
  return 0;
}

int main() {
  try {
    return run();
  } catch (const std::exception& problem) {
    log(LogLevel::Error, problem.what());
    return 1;
  }
}
```

`log.hpp` and `sd_notify.hpp` are new in this module. You use the finished ones from `netkit` here and write your own in the lab.

**Run it:**

```text
$ g++ -std=c++20 -O2 -s -I ~/course/code/netkit/include \
      mini_sentinel.cpp -o sentinel
$ ./sentinel
version bench
temperature 21.4375 C
```

The green LED blinks once per second. Press the button: "freezing on purpose" appears, and the LED stops, either on or off. Ctrl-C does nothing now! `SIGINT` is blocked and waits for a loop that never comes back. Open the second window and type `pkill -KILL -x sentinel`.

**Why.** This is what a hang looks like in real life. The process is there, uses no processor time and answers nobody. The blinking LED comes from the loop itself, so it is honest. An LED that is switched on once at the start would still glow.

`version()` asks Linux where the running program lies. `/proc/self/exe` is a link to it, and the name of the folder is the version. Here the folder is called `bench`. In the next step it will be `1.0.0`, and nobody has to remember to change a number in the source.

## Step 2: A home and a unit

**Goal:** systemd runs the program as its own user.

An account, a release folder, and the sign that points to it:

```text
$ sudo useradd --system --no-create-home \
       --shell /usr/sbin/nologin sentinel
$ sudo mkdir -p /opt/sentinel/releases/1.0.0
$ sudo install -m 755 sentinel /opt/sentinel/releases/1.0.0/
$ sudo ln -s releases/1.0.0 /opt/sentinel/current
```

(If you made the user in lesson 1, `useradd` says that it exists. Fine.) `install` copies a file and sets its permissions in one go. Now the unit, with `sudo nano /etc/systemd/system/sentinel.service`:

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

**Run it:**

```text
$ systemd-analyze verify /etc/systemd/system/sentinel.service
$ sudo systemctl daemon-reload
$ sudo systemctl start sentinel
$ journalctl -u sentinel -o cat
version 1.0.0
temperature 21 C
Started sentinel.service - Sentinel sensor node.
```

`verify` is silent if all is well. The line "Started" may come before or after the others here. The LED blinks, and it goes on blinking when you log out.

**Why.** Look at `ps -o user,args -C sentinel`. The program runs as `sentinel`, a user who cannot log in and owns nothing. It reaches the pins because of the two groups.

Now press the button. The LED stops, and nothing happens. Wait as long as you like. `systemctl status sentinel` says `active (running)`, in friendly green. End it with `sudo systemctl stop sentinel`. That takes 90 seconds, because the frozen program ignores SIGTERM and systemd is patient. Both things need a cure.

## Step 3: Report for duty

**Goal:** the program says when it is ready, and proves that its loop turns.

Four changes in `mini_sentinel.cpp`. First, more includes: `<cstdlib>` and `<fstream>` with the others, and `"nk/sd_notify.hpp"` below `"nk/log.hpp"`.

Second, a function above `freeze()`, so that we can see how often we were started:

```cpp
// Counts our starts in the one folder where the service may write. One small write per start.
int count_start() {
  const char* folder = std::getenv("STATE_DIRECTORY");   // set by systemd
  if (folder == nullptr) return 0;
  const std::string path = std::string(folder) + "/starts";
  int starts = 0;
  std::ifstream(path) >> starts;
  std::ofstream(path) << ++starts << "\n";
  return starts;
}
```

Use it in `run()`:

```cpp
  log(LogLevel::Info, "version " + version() + ", start number " + std::to_string(count_start()));
```

Third, give the watchdog a timer, `nk::TimerFd blink, sample, watchdog;`, and put this below `sample.arm(60s, 60s);`:

```cpp
  // The proof of life comes from the loop that does the work, not from a thread of its own.
  if (const auto interval = nk::watchdog_interval()) {
    loop.add(watchdog.fd(), EPOLLIN, [&](std::uint32_t) {
      watchdog.acknowledge();
      nk::sd_notify("WATCHDOG=1");
    });
    watchdog.arm(*interval, *interval);
    log(LogLevel::Info, "watchdog: reporting every " + std::to_string(interval->count()) + " ms");
  }
```

Fourth, the two other messages. `READY=1` goes between `bench.yellow->set(false);` and `loop.run();`, and `STOPPING=1` right after `loop.run();`:

```cpp
  bench.yellow->set(false);
  nk::sd_notify("READY=1");
  loop.run();

  nk::sd_notify("STOPPING=1");
```

In the unit, extend `[Service]`:

```ini
Type=notify
StateDirectory=sentinel
Restart=on-failure
RestartSec=2
WatchdogSec=10
TimeoutStopSec=10
```

**Run it.** Compile as in step 1, then install and start:

```text
$ sudo install -m 755 sentinel /opt/sentinel/releases/1.0.0/
$ sudo systemctl daemon-reload
$ sudo systemctl start sentinel
$ journalctl -u sentinel -o cat -n 5
Starting sentinel.service - Sentinel sensor node...
version 1.0.0, start number 1
temperature 21 C
watchdog: reporting every 5000 ms
Started sentinel.service - Sentinel sensor node.
```

**Why.** "Started" now always comes last, after the sensor has been read, because systemd waited for `READY=1`. The watchdog message is sent by a timer **in the event loop**. If any handler blocks, the timer is not served, and the silence begins by itself.

If you see `Text file busy`, the program is still running. `install` normally avoids that by making a new file; `cp` does not.

## Step 4: Freeze it

**Goal:** see the pedal at work.

Follow the log in the second window with `journalctl -u sentinel -f`, then press the button. Watch the green LED and count. From a recorded run, with the time in seconds in front:

```text
912.30  freezing on purpose
920.38  sentinel.service: Watchdog timeout (limit 10s)!
920.38  sentinel.service: Killing process 165 (sentinel) with signal SIGABRT.
922.63  sentinel.service: Scheduled restart job, restart counter is at 1.
922.69  version 1.0.0, start number 2
922.69  temperature 21 C
```

10.4 seconds from the freeze to the next start. The LED blinks again, and you did nothing.

**Why.** The last sign of life came shortly before the freeze, so the 10 seconds were partly used up already. Then come 2 seconds of `RestartSec`. The longest possible time is 12 seconds plus start-up. That is a number you can put into a data sheet: "recovers from a hang within 13 seconds".

Try `kill -STOP` as well: `sudo systemctl kill -s STOP sentinel` halts the process from outside, wherever it is. The effect is the same. The watchdog doesn't care about the reason.

> **Pi 4B limit:** When a process ends, the kernel takes back its GPIO lines, and a pin may return to being an input. So an LED can go dark during those two seconds. For an LED that is fine. Whenever a pin controls something more serious, ask what it does while its program is dead.

## Step 5: Put up the walls

**Goal:** the complete unit from lesson 3.

First note the grade of the unit you have: `systemd-analyze security sentinel.service | tail -1`. Then install the finished file. It starts the rollback unit after a failure, and you will build that in the lab, so leave its line out for now:

```text
$ cd ~/course/code/m21-shipping/units
$ grep -v '^OnFailure' sentinel.service | \
      sudo tee /etc/systemd/system/sentinel.service > /dev/null
$ systemd-analyze verify /etc/systemd/system/sentinel.service
$ sudo systemctl daemon-reload
$ sudo systemctl restart sentinel
$ systemd-analyze security sentinel.service | tail -1
→ Overall exposure level for sentinel.service: 1.5 OK :-)
```

(With `Environment=NK_SIM=1`, add the line again.) Check that the device still does its work: the LED blinks, a temperature appears, the start number went up. Then look at the process:

```text
$ grep -E 'CapEff|NoNewPrivs' /proc/$(systemctl show -P MainPID sentinel)/status
CapEff:	0000000000000000
NoNewPrivs:	1
```

**Why.** No capabilities, and no way to gain any. The start number still goes up, because `/var/lib/sentinel` is the one place where the service may write.

The file also contains the start limit: at most three starts in two minutes. **Every** start counts, yours too. Press the button again as soon as the LED blinks, and repeat. After the third start the next hang is final, and `systemctl status` says "Start request repeated too quickly". Better a service that stays down and says so than one that restarts forever. Bring it back:

```text
$ sudo systemctl reset-failed sentinel
$ sudo systemctl start sentinel
```

## Step 6: Without you

**Goal:** the device starts at boot, and the hardware watches over systemd.

```text
$ sudo systemctl enable sentinel
$ systemctl show -p RuntimeWatchdogUSec
$ sudo mkdir -p /etc/systemd/system.conf.d
$ sudo nano /etc/systemd/system.conf.d/90-watchdog.conf
```

```ini
[Manager]
RuntimeWatchdogSec=15
```

The second command shows what was set before; 0 means off. Now reboot with `sudo reboot`, and don't log in. Watch the breadboard. Yellow, then green blinking, within a minute or so. Log in and check. Expected on the Pi:

```text
$ systemctl show -p RuntimeWatchdogUSec
RuntimeWatchdogUSec=15s
$ systemctl is-active sentinel
active
$ cat /proc/sys/kernel/panic
0
```

**Why.** systemd now feeds the chip about every 7.5 seconds. If the kernel or systemd stands still, the Pi resets after 15 seconds at most. The name `90-…` makes sure that your file is read after those of the system.

You can test even this, once. The next command crashes the kernel on purpose. If `/proc/sys/kernel/panic` shows 0, the crashed kernel stays as it is, and only the hardware can help. Any other number is a time in seconds after which the kernel restarts the Pi by itself, so you would not be testing the watchdog.

```text
$ sudo systemctl stop sentinel
$ sync
$ echo c | sudo tee /proc/sysrq-trigger
```

SSH freezes. Within about 15 seconds the Pi resets, and a minute later the green LED blinks. `sync` came first, so that nothing important was waiting in memory.

> **Safety:** Do this only on your own Pi and not every day. A crash is as rude to the microSD card as pulling the plug.

## What you built

A device that starts without you, tells the world when it is ready, comes back from a hang in 12 seconds and from a dead kernel in about a minute, and cannot touch anything that it doesn't need. The finished program is in `~/course/code/m21-shipping/tutorial/mini_sentinel.cpp`, and the units are in `m21-shipping/units/`.

One thing you did by hand twice: `sudo install`. That works while the Pi is on your desk. The lab replaces it with an updater that trusts nobody but you.
