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

Raspberry Pi 4 Model B, microSD card, official 5 V / 3 A supply, breadboard, jumper wires, 3 LEDs (red, yellow, green), 3 × 330 Ω resistors, 1 push button, 1 TMP102 temperature breakout. Without the TMP102, the course falls back to the Pi's own CPU temperature.
