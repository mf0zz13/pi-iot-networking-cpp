# Is it finished?

**Where we are.** Lesson 1 gave you a list, lessons 2 and 3 a drawing and an order, lesson 4 a way to search. This last lesson closes the circle: it puts the program into the service from module 21 and goes through the list with a pencil.

## Tested and accepted are two things

When you buy a house, the electrician has tested every cable. Still, on the day you get the keys you walk through every room yourself and switch on the lights. The first is a test, the second is the **acceptance**: the finished thing, in its real place, against the list you agreed on.

The automated tests run on a simulated bench. They cannot see an LED that is wired the wrong way round, a unit file with a typing error, or a sensor that sits in the warm air of the processor. So every requirement gets two entries: which test covers it, and what *you* do on the bench.

| No. | Test | On the bench |
|---|---|---|
| R1 | m2, m6 | warm the sensor with a finger, press the button |
| R2 | m2, m4 | stop the broker for ten minutes; `dropped` stays 0 |
| R3 | m3 | `mosquitto_sub -t 'sentinel/+/status' -v`, then kill the device |
| R4 | m5 | switch each LED; send nonsense |
| R5 | m1, m8 | in a copy of the settings, started by hand: name another CA's file as `ca_file` |
| R6 | m1, m3 | name the state from three metres away |
| R7 | m6 | open the page on your phone |
| R8 | m7 | press the button while `lab_finder listen` runs |
| R9 | m3 | read the delays in the journal |
| R10 | m1, m8 | `time sudo systemctl stop sentinel` |
| R11 | – | pull the network cable, reboot, plug it in after two minutes |
| R12 | m2 | watch for "saved" in the journal during an hour online |

> **Common mistake:** Forgetting that systemd counts your starts as well. Module 21 allows three in two minutes. Stop, start, kill and change something quickly enough, and the fourth start is refused, the rollback acts, and the *old* release is running. Type `sudo systemctl reset-failed sentinel` before each experiment.

R11 has no automated test. A test program cannot reboot your Pi. An honest table shows such holes, so that somebody fills them by hand.

## Into the service

The unit from module 21 stays as it is. Our program needs three additions, and we don't edit the file for them. Next to a unit there may be a folder with the unit's name and `.d` at the end. systemd reads every `.conf` file in it after the unit, and what it finds there wins. Such a file is called a **drop-in**. When a new release brings a new unit file, your additions survive.

`units/capstone.conf`:

```ini
[Service]
# One line: MQTT_PASSWORD=...     The file belongs to root, mode 600.
EnvironmentFile=/etc/sentinel/sentinel.env
# The loop stands still while the device looks up a name and connects. The limits for the lookup:
Environment="RES_OPTIONS=timeout:2 attempts:1"
# The sums are in lesson 2. A sign of life may be 15 s old when an attempt begins that takes 14 s.
WatchdogSec=30
TimeoutStopSec=20
```

- `EnvironmentFile` is read by systemd itself, as root. The user `sentinel` cannot read the file, and does not have to.
- `RES_OPTIONS` is read by the C library, inside `getaddrinfo`. Without it, a silent name server costs 5 seconds per try, and there are two tries.
- `WatchdogSec` and `TimeoutStopSec` replace the 10 seconds of module 21.

### When may it say READY?

Sentinel sends `READY=1` when its settings are good, its parts exist and it is about to connect. It does not wait for the broker. If it did, a broken router would make systemd believe that the *release* is broken. After three starts the rollback would replace a good program, and that would not repair the router.

The opposite case is as interesting. If the settings are wrong, the device goes to Fault: red LED, reason in the log, and **no** `READY=1`. After 30 seconds systemd gives up on this start and tries again. After three tries the rollback acts. If it was the new release that did not understand the old settings, that is exactly right. If it was your typing error, it is confusing: after about 100 seconds the old release runs, with no word about settings in its last lines. Look further up in the journal.

## See it in C++

`demos/witness.cpp` does what you would do if you had an hour to stare at the status page. It asks once per second and reports each change.

```cpp
// Watches a device from the outside, through its status page, and judges what it has seen.
//   witness HOST PORT SECONDS
// Prints a line whenever something changes that a person should know. Exit code 0 = no complaint.
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>
#include <thread>

#include "nk/http.hpp"
#include "nk/json.hpp"

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

int main(int argc, char** argv) {
  if (argc != 4) {
    std::cerr << "usage: witness HOST PORT SECONDS\n";
    return 2;
  }
  const nk::Url url{"http", argv[1], static_cast<std::uint16_t>(std::stoi(argv[2])), "/api/status"};
  const auto start = Clock::now();
  const auto end = start + std::chrono::seconds(std::stoi(argv[3]));

  std::string last_state;
  long first_delivered = -1, delivered = 0, dropped = 0, last_uptime = 0, most_waiting = 0;
  int silent = 0, restarts = 0;
  while (Clock::now() < end) {
    std::string state = "no answer";
    try {
      auto facts = nk::parse_flat_json(nk::http_get(url, 3s).body);
      state = facts.at("state");
      const long uptime = std::stol(facts.at("uptime_s"));
      if (uptime < last_uptime) {               // it began to count again
        ++restarts;
        first_delivered = 0;
      }
      last_uptime = uptime;
      delivered = std::stol(facts.at("delivered"));
      dropped = std::stol(facts.at("dropped"));
      most_waiting = std::max(most_waiting, std::stol(facts.at("waiting")));
      if (first_delivered < 0) first_delivered = delivered;
    } catch (const std::exception&) {           // no connection, no JSON or a missing field
      ++silent;
    }
    if (state != last_state) {
      const auto t = std::chrono::duration_cast<std::chrono::seconds>(Clock::now() - start).count();
      std::cout << "  " << t << " s: " << state << std::endl;
      last_state = state;
    }
    std::this_thread::sleep_for(1s);
  }
  std::cout << "delivered " << delivered - first_delivered << ", most waiting " << most_waiting << ", dropped "
            << dropped << ", restarts " << restarts << ", questions without an answer " << silent << "\n";
  const bool fine = last_state == "Online" && dropped == 0 && restarts == 0 && delivered > first_delivered;
  std::cout << (fine ? "no complaint\n" : "look into it\n");
  return fine ? 0 : 1;
}
```

- A restart is visible from outside, although nobody reports it: `uptime_s` becomes smaller.
- "No answer" does not count as a complaint on its own. While the device connects, its loop stands still, and a question may have to wait. What counts is the state at the end, and that nothing was dropped.

## Run it

It needs a device with a status page, so come back here after milestone 6. This is our solution, with a reading every two seconds and a broker that was stopped for about ten seconds:

```text
$ ./build/m22/witness 127.0.0.1 8080 32
  0 s: no answer
  2 s: Online
  12 s: Backoff
  21 s: Online
delivered 15, most waiting 4, dropped 0, restarts 0, questions without an answer 2
no complaint
```

The first two seconds are the start of the program with its lamp test. The rest is requirement R2 and R9 in one picture.

> **Pi 4B limit:** The TMP102 sits a few centimetres from a processor that can reach 60 °C and more. If your room seems to have 29 °C, the software is right and the place is wrong. Move the breadboard away from the board as far as the wires allow.

> **Common mistake:** Accepting the device on the day it is finished, with everything warm and running. Most failures of small devices happen at the edges: the first start after a power cut, the hour in which the router restarts. Test those on purpose.

> **On the bench:** Nothing to install yet. Look at `m22-capstone-build/units/`: one settings file, one drop-in. Compare each line of the settings with the table in lesson 1.

## Check yourself

1. Why does the password go into `sentinel.env` and not into `sentinel.conf`?

<details><summary>Answer</summary>The settings file must be readable for the service, and people copy it to other devices or send it to somebody who is helping. The env file belongs to root alone, and systemd hands the value over.</details>

2. The broker is off, and the device is started by systemd. Which LEDs are on, and what does `systemctl status` say?

<details><summary>Answer</summary>Red and yellow, or yellow alone during an attempt. <code>active (running)</code>, because the device is ready. It does its job: it measures and saves.</details>

3. `witness` prints "restarts 1". The device looks healthy now. Is that acceptable?

<details><summary>Answer</summary>Only if you know the reason. Look into the journal: a watchdog, a crash, or a person with <code>systemctl restart</code>? Requirement R11 allows recovery, it does not make crashes normal.</details>

## Recap

- Tests check the program, acceptance checks the finished thing in its place. Each requirement needs both, or an honest hole.
- A drop-in changes a service without touching its unit.
- READY means "I do my job", not "the world is fine".

Enough planning. In the tutorial we build milestone 1 together, and three LEDs light up.
