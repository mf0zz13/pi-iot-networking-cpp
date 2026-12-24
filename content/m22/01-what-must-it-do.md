# What must it do?

**Where we are.** You have a library of your own, a circuit that has been on the desk since module 05, a broker with a lock from module 17, and a service unit from module 21. Every part has passed its tests. But there is no device yet. This module puts the parts into one program, `sentinel`. Nothing here is new, and that is why it is hard: from now on the problems are *between* the parts.

## Wishes and requirements

"It should be reliable" is a wish. Nobody can build a wish, and nobody can say when it is done. An architect who hears "a bright room" writes down "a window of two square metres, facing south". You can order that, and you can check it.

> **Key term — requirement:** one sentence about what the finished device does, worded so that a stranger can test it.

The trick is to ask "how would I see that it is *not* so?" until there is an answer.

| Wish | How would I see the opposite? | Requirement |
|---|---|---|
| it loses no data | a reading is missing after an outage | R2 |
| it is secure | it talks to a false broker | R5 |
| it is easy to find | I have to look into the router | R8 |
| it is polite | `systemctl stop` needs SIGKILL | R10 |

## The list for Sentinel

| No. | The device … |
|---|---|
| R1 | measures every `interval_s` seconds (10), with or without a network |
| R2 | delivers every reading at least once and in order, also after an outage of up to 24 hours |
| R3 | keeps its status topic true: `online` while it obeys, `offline` after a planned end or a crash |
| R4 | obeys `led` and `report`, and refuses every other command without any side effect |
| R5 | sends its password only over TLS, to a broker whose certificate it has checked |
| R6 | shows its state with three LEDs that can be read from across the room |
| R7 | serves a read-only status page to the home network |
| R8 | answers discovery questions, and announces itself when the button is pressed |
| R9 | comes back by itself after every network failure, with delays that grow to 60 seconds |
| R10 | ends within 20 seconds of SIGTERM, and saves its readings first |
| R11 | starts at boot, even if there is no network yet, and recovers from a hang |
| R12 | leaves the SD card alone while the broker answers, and writes at most once a minute otherwise |

Read R2 again. It says *at least* once, so a receiver may see a reading twice. It says 24 hours, not "for ever". And it says nothing about a power cut. If the plug is pulled, the readings since the last save are gone: up to `save_every_s` seconds. That is a decision from module 20, a trade against the wear of the card, and it belongs in the open.

So does a second gap. A reading needs a date. As long as nobody has set the clock since boot, readings wait in memory without one, at most 1000 of them. At 10 seconds each, that is not quite three hours. They are not counted as waiting, and a restart loses them. So the 24 hours of R2 hold for a device whose clock has been right once since boot.

## What it does not do

This list is as important as the other one. Without it, a project grows until it is never finished.

- No switching over HTTP. The page has no password, so it can only be read (R7). Commands go through the broker, which knows its users.
- No settings through the network. They are in a file, and a person with SSH changes them.
- No updates from inside the program. That is the job of the updater from module 21, which has rights that `sentinel` must not have.
- No second sensor. One metric that never gets lost is worth more than five that do.

## The numbers behind the words

Where do 10 seconds, 60 seconds and 24 hours come from? Out of the limits of the hardware, by arithmetic.

> **Pi 4B limit:** The microSD card is the part that wears out first. Its limit is behind R12 and `save_every_s`. The memory is not the problem: a whole day of readings fits into less than one megabyte.

## See it in C++

`demos/numbers.cpp` turns four settings into bytes, hours and card writes. It does not guess the size of a message. It builds one with `encode_publish` from module 17 and counts.

```cpp
// What do the settings of a device mean in bytes, hours and card writes?
//   numbers INTERVAL_S SAVE_EVERY_S SPOOL_MAX ROUND_TRIP_MS
#include <cstdlib>
#include <iostream>
#include <string>

#include "nk/json.hpp"
#include "nk/mqtt.hpp"
#include "nk/sensor.hpp"

int main(int argc, char** argv) {
  if (argc != 5) {
    std::cerr << "usage: numbers INTERVAL_S SAVE_EVERY_S SPOOL_MAX ROUND_TRIP_MS\n";
    return 2;
  }
  const double interval = std::atof(argv[1]), save_every = std::atof(argv[2]);
  const double spool_max = std::atof(argv[3]), round_trip = std::atof(argv[4]);
  if (interval <= 0 || save_every <= 0 || spool_max <= 0 || round_trip <= 0) {
    std::cerr << "all four must be positive numbers\n";
    return 2;
  }

  // Not a guess: we build one real packet and count its bytes.
  const nk::Reading reading = nk::SimulatedSensor().read();
  const std::string json = nk::JsonObject()
                               .add("metric", reading.metric)
                               .add("value", 21.438)
                               .add("unit", reading.unit)
                               .add("time_ms", reading.unix_ms)
                               .str();
  const nk::MqttMessage message{"sentinel/sentinel-01/telemetry", nk::Bytes(json.begin(), json.end()), 1};
  const double packet = static_cast<double>(nk::encode_publish(message, 1).size());

  const double day = 86400;
  std::cout << "one reading:            " << json.size() << " bytes of JSON, " << packet << " as MQTT packet\n"
            << "per day:                " << day / interval << " readings, "
            << day / interval * packet / 1e6 << " MB\n"
            << "outage without loss:    " << spool_max * interval / 3600 << " hours\n"
            << "spool file, full:       " << spool_max * static_cast<double>(json.size() + 8) / 1e6 << " MB\n"
            << "card writes in outage:  " << day / save_every << " per day\n"
            << "a power cut may cost:   " << save_every / interval << " readings\n"
            << "catching up after it:   " << spool_max * round_trip / 1000 / 60 << " minutes\n";
}
```

- The `+ 8` is the header of a spool record: length and CRC, four bytes each.
- `round_trip` is the time from a PUBLISH to its PUBACK. We send one reading at a time and wait for the answer, so this time decides how fast the device catches up.

## Run it

Our settings, with a broker 40 ms away:

```text
pi@sentinel:~/course/code $ cmake -S m22-capstone-build -B build/m22
pi@sentinel:~/course/code $ cmake --build build/m22 -j2
pi@sentinel:~/course/code $ ./build/m22/numbers 10 60 8640 40
one reading:            74 bytes of JSON, 110 as MQTT packet
per day:                8640 readings, 0.9504 MB
outage without loss:    24 hours
spool file, full:       0.70848 MB
card writes in outage:  1440 per day
a power cut may cost:   6 readings
catching up after it:   5.76 minutes
```

The build takes some minutes the first time, because it includes eight test programs. Now somebody asks for a reading every second, and for no loss at a power cut:

```text
$ ./build/m22/numbers 1 1 8640 40 | grep -E 'outage|cost'
outage without loss:    2.4 hours
card writes in outage:  86400 per day
a power cut may cost:   1 readings
```

One small word in a wish, sixty times the wear. With the numbers on the table you can talk about it. Without them you find out when the first cards die.

> **Common mistake:** Starting with the code and writing the requirements afterwards. They will then describe whatever the program happens to do. A list like that cannot find a mistake.

> **On the bench:** Print the table R1 to R12 or copy it by hand, and put it next to the breadboard. In lesson 5 you tick it off. Look at the circuit too: three LEDs, a button, a TMP102. Each one appears in at least one line of the list.

## Check yourself

1. "The device reacts quickly to commands." Turn it into a requirement.

<details><summary>Answer</summary>For example: "While it is online, an LED changes within one second after the command was published." You could test that with a clock. In our design one thing can break it: a loop that stands still. More about that in lesson 2.</details>

2. The broker is unreachable for 30 hours. Which readings are lost, and which requirement is broken?

<details><summary>Answer</summary>The spool holds 8640 readings, which is 24 hours. The oldest 6 hours are dropped. No requirement is broken: R2 promises 24 hours, and says so.</details>

3. Why does R3 say "while it obeys" and not "while it is connected"?

<details><summary>Answer</summary>Because of rule 2 from module 17. A connection without a subscription to the command topic looks fine and obeys nothing.</details>

## Recap

- A requirement can be tested by a stranger. Ask how you would see that it is not met.
- The list of things the device does not do keeps the project finishable.
- Intervals and sizes come from arithmetic with the limits of the Pi, not from taste.

You know what the device must do. Next you decide which part does it, and which part must not.
