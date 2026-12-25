---
name: course-bench
description: "Run a module on the real Raspberry Pi 4B with the breadboard and replace predictions with facts."
version: 1.0.0
platforms: [linux]
metadata:
  hermes:
    tags: [course]
    category: course
---

# On the bench

Until now this module was only simulated. You find out what really happens.

**All contact with the bench Pi goes through `hermes/scripts/bench.py`.** Don't open your own ssh session: the script is the list of what Mike allowed.

## Safety
> Never tell Mike to change wiring with the power on. Never suggest a resistor under 330 Ω, a 5 V pin, or more than 8 mA on one pin.
> Stop and block the card if an output looks like a wiring fault: a pin that never changes, a sensor that vanishes, throttling, a temperature over 80 °C.
> Commands that change Wi-Fi, routes or firewall on the bench Pi are Mike's to run, with a screen and keyboard attached.

## Steps
1. `bench.py facts`. Compare with `SYLLABUS.md`: board, system, compiler, OpenSSL.
2. `bench.py test NN`: the real compiler on the real processor.
3. Find every prediction: `grep -n "Expected on the Pi" content/mNN/*.md`.
4. For each one a program can show: `bench.py run NN <program>`. Replace the prediction with the real output and drop the label. Where the numbers vary, say so in the text.
5. For each one that needs hands (pressing the button, looking at an LED, pulling a cable, rebooting in the dark): collect them in ONE list. Block the card once with `kanban_block` (kind `needs_input`):
   - what to have ready, wiring first, power off,
   - numbered steps, each with exactly what to look for,
   - the question to answer. Make it answerable from a phone: "yes / no / what you saw instead".
6. If the text was wrong, correct it here and note the finding with its evidence.

If the script says `NEEDS MIKE`, block the card with that sentence and what he has to do. Don't look for a way around it.

## Finish the card
Write `qa/bench/mNN.json`: `{"verdict": "passed|passed with notes|failed|waived by Mike", "facts": […], "confirmed": […], "changed": […], "not_checked": […]}`. Only Mike can waive.
Then `gate.py NN`, commit, and `kanban_complete`. A `failed` verdict blocks the card instead.
