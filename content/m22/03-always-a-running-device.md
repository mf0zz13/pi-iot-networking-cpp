# Always a running device

**Where we are.** You have the requirements and the drawing. Seven files are waiting, with about 600 lines. The natural way is to write them one after the other and to press "start" at the end. Then nothing works, and the reason can be in any of the 600 lines. This lesson gives you an order in which the program runs from the first hour on.

## A bridge begins with a rope

People who built a bridge over a gorge did not begin with half a bridge. They shot one thin line across. With the line they pulled a rope, with the rope a cable. From the first moment there was a connection from one side to the other, and it only ever got stronger.

> **Key term — walking skeleton:** a program in which every part exists and is connected from the start, although most parts are only stand-ins. It does almost nothing, but it does it from one end to the other.

A **stand-in** has the right shape and no content. The function exists, takes the right arguments and returns something harmless. "Harmless" needs a thought each time. For the uplink it is "not connected", because the device can live with that. "Sent!" would be a lie that loses data.

## The eight milestones

| No. | You build | You see on the bench | Test group |
|---|---|---|---|
| 1 | settings, states, clean end (tutorial) | lamp test, then red or yellow | `test_m1_boot` |
| 2 | outbox and measuring | press the button: a value in the log | `test_m2_outbox` |
| 3 | the uplink | green; stop the broker: red and yellow | `test_m3_uplink` |
| 4 | readings travel, with confirmation | green while an outage is caught up | `test_m4_outage` |
| 5 | commands | an LED obeys your laptop | `test_m5_commands` |
| 6 | the status page | the LEDs, shown on your phone | `test_m6_page` |
| 7 | discovery | press the button: your laptop finds the Pi | `test_m7_discovery` |
| 8 | TLS and systemd | the LEDs come to life after a reboot | `test_m8_service` |

Why this order? Each step needs only the ones before it, and the dangerous one comes early. The danger in this project is losing readings, so the outbox is second and the outage is fourth. A nice page on a device that forgets data would be the wrong way round.

Two rules make it work:

1. **Do not start milestone 5 while a test of milestone 4 is red.** Otherwise you search two mistakes at the same time, and they hide each other.
2. **Keep a copy of every working state.** `cp -r m22-capstone-build/lab/starter ~/m4-works` takes a second. If the next hour goes wrong, you go back one hour, not a day.

## The stand-ins say so themselves

A forgotten stand-in is dangerous, because the program runs and says nothing. So in the starter every one of them calls `todo()`, once, with its number. Look at the log and you know what is still open.

## See it in C++

`demos/skeleton.cpp` is a device with one finished part and two stand-ins.

```cpp
// A walking skeleton: every part exists from the first day, but some are only a stand-in. The program
// runs from end to end, and says itself what is still missing.
#include <deque>
#include <iostream>
#include <optional>
#include <set>
#include <string>

#include "nk/sensor.hpp"

// Says once what is missing, and lets the program carry on.
void todo(const std::string& what) {
  static std::set<std::string> told;
  if (told.insert(what).second) std::cout << "  TODO " << what << "\n";
}

struct Outbox {                                   // finished
  std::deque<std::string> waiting;
  void add(std::string reading) { waiting.push_back(std::move(reading)); }
};

struct Uplink {                                   // a stand-in: right shape, no content
  bool send(const std::string&) {
    todo("2: talk to the broker");
    return false;                                 // harmless: "not delivered" loses nothing
  }
};

struct Page {                                     // a stand-in as well
  std::string text(std::size_t) {
    todo("3: the status page");
    return "not built yet";
  }
};

int main() {
  nk::SimulatedSensor sensor;
  Outbox outbox;
  Uplink uplink;
  Page page;
  for (int round = 1; round <= 3; ++round) {
    outbox.add(std::to_string(sensor.read().value));
    while (!outbox.waiting.empty() && uplink.send(outbox.waiting.front())) outbox.waiting.pop_front();
    const std::string text = page.text(outbox.waiting.size());
    std::cout << "round " << round << ": " << outbox.waiting.size() << " waiting, page: " << text << "\n";
  }
}
```

- `told.insert(what).second` is `true` only if the text was not in the set yet. So each TODO appears once and does not flood the log.
- `main` is already finished. When `Uplink::send` gets its content, no other line has to change. That is the point of the skeleton.

## Run it

```text
$ ./build/m22/skeleton
  TODO 2: talk to the broker
  TODO 3: the status page
round 1: 1 waiting, page: not built yet
round 2: 2 waiting, page: not built yet
round 3: 3 waiting, page: not built yet
```

## One test group at a time

`./check.sh 22` runs all eight groups. While you work on one milestone, build and run only its own program:

```text
$ cmake --build build/m22 -j2 --target lab_sentinel test_m3_uplink
$ ./build/m22/test_m3_uplink
```

`lab_sentinel` has to be in that line. The tests start the real program as a separate process, so an old binary would be tested with new hopes. If a test waits for something that is still a stand-in, it stops early and tells you which one:

```text
  FAIL  one after the other: CONNECT with a will, SUBSCRIBE, and only then "online"
        this cannot work yet
        Still open: TODO 3a: connect to the broker
```

> **Pi 4B limit:** A 2 GB Pi compiles these files with `-j2` without trouble. One compiler needs almost 500 MB for `sentinel.cpp`, so `-j4` would want nearly 2 GB for itself. Such a board does not have that to spare.

> **Common mistake:** Making a test green by changing the test. If you believe that a test is wrong, find the requirement in lab.md that it checks. One of the three is wrong: the test, the text or your code. Bet on the code first.

> **On the bench:** Before you go on, check the circuit alone, without your new program: `./build/m15/lab_bench_api` from module 15 and three `curl` commands, one for each LED. If the hardware is fine today, you can stop suspecting it later.

## Check yourself

1. Someone writes the stand-in `send()` with `return true;`. What will the skeleton show, and why is it bad?

<details><summary>Answer</summary>"0 waiting" in every round, as if everything were working. The readings are thrown away. A stand-in should return the answer that makes the rest behave carefully.</details>

2. Why is the test of the outage number 4 and not number 8?

<details><summary>Answer</summary>Because losing readings is the biggest risk. If the design of the outbox were wrong, you would want to know it before five other parts depend on it.</details>

3. You changed `uplink.hpp`, built only `test_m3_uplink`, and nothing changed. Why?

<details><summary>Answer</summary>The test starts <code>lab_sentinel</code>, and that program was not built again. Name both targets.</details>

## Recap

- A walking skeleton runs from end to end on the first day. Stand-ins return harmless answers and announce themselves.
- Build in the order of risk, and only on green tests.
- Run one group with its own program, and rebuild `lab_sentinel` with it.

It will still go wrong at some point. Next: how to find a mistake that sits between two parts.
