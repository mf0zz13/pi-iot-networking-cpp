# Networked devices in C++, on a Raspberry Pi 4B

A 23-module, roughly 90-hour course. It starts at basic C++ and ends with a breadboard device that reads a temperature sensor, talks MQTT over TLS across the internet, obeys remote commands, survives outages and takes signed updates.

Read it as a website (link in the project notes) or as Markdown in `content/`. Test results: `qa/RESULTS.md`. What is unfinished: `STATUS.md`.

| Where | What |
|---|---|
| `SYLLABUS.md` | Every module: what it assumes, what it introduces, its lab and its breadboard activity |
| `content/mNN/` | Lessons, guided tutorial, lab, lab walkthrough and quiz |
| `code/mNN-*/` | Demo programs, tutorial program, lab starter, solution and tests |
| `code/netkit/` | The finished library the labs build, one header at a time |
| `code/check.sh` | Grades a lab: `./check.sh 04` |
| `research/` | Sources and hardware facts the course relies on |
| `qa/` | Student-test results and review reports |
| `hermes/` | The next round: how a Hermes agent on a Raspberry Pi finishes and verifies the course. Start with `hermes/README.md` |
| `CONTRACT.md`, `AUTHORING.md` | Rules the module writers follow |

## Parts

**Before you buy,** read [the list in module 01, lesson 1](content/m01/01-meet-the-pi.md#the-parts-for-the-whole-course). Not every kind on sale fits the circuit.

- Raspberry Pi 4 Model B, microSD card (16 GB or larger) and official 5 V / 3 A USB-C supply
- 3 LEDs (red, yellow, green) and 3 × 330 Ω resistors with wire legs
- 1 through-hole push button with four legs, 6 × 6 mm
- 1 TMP102 temperature breakout for 3.3 V, pins already soldered, address `0x48`. Without it, the course falls back to the Pi's own CPU temperature
- 1 breadboard with a − rail and at least 30 rows
- Jumper wires: 10 or more male-to-female, about 20 cm, and 4 or more male-to-male, 10 cm or longer
