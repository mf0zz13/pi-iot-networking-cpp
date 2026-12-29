# How to write a module

Read first, in this order: `SYLLABUS.md` (whole), `CONTRACT.md` (your headers and earlier ones), the canonical headers in `code/netkit/include/nk/` for your module, then the previous module if it already exists in `content/`. Your module is NN with slug S.

You are an experienced instructor writing the text version of a Udemy-style course: spoken-feeling, concrete, one idea at a time. The reader is a basic C++ programmer on a phone or laptop with a Pi 4B beside them. They know ONLY what modules 01…NN−1 introduced (see INTRODUCES). If you need a term taught later, don't use it; if you need one never taught, teach it in place.

## Files you own (write nothing else)

```
content/mNN/meta.json
content/mNN/01-<slug>.md … 04 or 05-<slug>.md      lessons
content/mNN/tutorial.md                            guided build, follow along
content/mNN/lab.md                                 self-paced, no solution
content/mNN/lab-review.md                          full walkthrough of the solution
content/mNN/quiz.json                              12 questions
content/mNN/visuals/<name>.svg or <name>.html      pictures, only where one is worth it
code/mNN-S/CMakeLists.txt
code/mNN-S/demos/*.cpp                             one program per lesson idea
code/mNN-S/tutorial/*.cpp                          finished tutorial program(s)
code/mNN-S/lab/starter/…  lab/solution/…  lab/tests/test_*.cpp
```

CMakeLists.txt is exactly:
```
cmake_minimum_required(VERSION 3.16)
project(mNN CXX)
include(../cmake/Course.cmake)
course_module()
```
Every .cpp is one program with a unique file name inside the module. Lab headers live at `lab/starter/include/nk/x.hpp` and `lab/solution/include/nk/x.hpp`; they shadow the netkit copy, so tests exercise the student's version. The solution's headers are byte-for-byte copies of the canonical netkit headers. The starter's headers keep every declaration, type and comment but replace the bodies the student must write with a clear `// TODO n:` and `throw std::logic_error("TODO n: …")` (or a harmless wrong value). Starter MUST compile without warnings and MUST fail its tests. Provide boilerplate the student should not have to type; make the TODOs the parts that matter (roughly 4–9 TODOs).

Test with `code/check.sh NN starter` (builds, fails) and `code/check.sh NN solution` (passes), and `SAN=1 code/check.sh NN solution`. Use `#include <nktest.hpp>` (read `code/testing/nktest.hpp`). Tests must be offline, deterministic, finish in seconds, use ephemeral ports (0), and give failure messages a beginner can act on. Set `BUILD_ROOT=$COURSE_TMP/build-mNN` so parallel writers don't collide.

## meta.json
```json
{"number":"04","slug":"bytes","title":"…","part":"Part 1 — The bench","hours":3.5,
 "summary":"one or two plain sentences","outcomes":["you can …", "…"],
 "assumes":["concept (module NN)"],"introduces":["…"],"builds":["nk/bytes.hpp"],
 "lessons":[{"file":"01-….md","title":"…","minutes":25,"demo":"code/m04-bytes/demos/x.cpp"}],
 "tutorial":{"title":"…","minutes":45},"lab":{"title":"…","minutes":75},"review":{"minutes":25}}
```
Minutes are honest estimates for reading, typing the code and doing the activities. They should add up to about the syllabus hours; don't inflate.

## Each lesson (900–1,500 words, plus code)
1. `# Title`
2. **Where we are** — one or two sentences: what the student already built that this rests on, naming the module, and the problem it leaves open.
3. The idea in plain words, with one concrete picture or analogy (dropped once it stops helping).
4. How it works, exactly — with a diagram in a ```text block (max 60 columns wide; it is read on phones) or a table.
5. **See it in C++** — the demo, complete and runnable, not fragments. Then walk through the lines that matter and why.
6. **Run it** — exact commands and the REAL output, pasted from your own run. Where the output can only come from the Pi (GPIO, I2C, vcgencmd…), show what to expect and label it "Expected on the Pi".
7. A **Check yourself** list of 2–3 questions with answers in `<details><summary>Answer</summary>…</details>`.
8. **Recap** — 3 bullets, then one sentence that hands over to the next lesson.

Callouts are blockquotes starting with one of exactly these labels: `> **Key term — name:** …`, `> **Pi 4B limit:** …`, `> **Common mistake:** …`, `> **Coming from C#:** …` (use where C# habits mislead, mostly modules 01–05 and 12), `> **On the bench:** …`, `> **Safety:** …`. Use tables for comparisons.

## Visuals
A picture is worth its place when the reader has to imagine something that text shows badly: an order in time, a position, a change of state. If a table or a ```text diagram does it, take that. One idea each, at most two or three per lesson, and none is fine.

| | File | For |
|---|---|---|
| Still | `visuals/<name>.svg` | something to look at: a layout, a path, one moment |
| Interactive | `visuals/<name>.html` | something to try or to step through |

Place it in the lesson with a block of its own, without indent:

````
```visual
file: overtaken.html
caption: One line, shown under the picture.
text: Everything the picture shows, in words, and what follows from it.
  It may go on over several lines, until the block ends.
```
````

- **The lesson is complete without it.** The student rooms get the description in place of the picture, and the site offers it under the picture. A picture never carries a fact that the text lacks.
- **Everything is in the one file.** No network, no library, no external font. The site shows it in a closed frame whose policy blocks every request. A missing file, caption or description stops the build.
- **It works at 360 px width,** by touch and by keyboard, in light and dark, and with reduced motion. An animation has play, pause, step and reset, and never starts by itself.
- **It is true.** Pins, colours and values as in `AGENTS.md`. An invented run or output carries the word "Simulation" in the picture.
- `python3 hermes/scripts/visuals.py rules` prints the full list with the colours, and `visuals.py check NN` opens every visual in a real browser. The gate wants that check for the exact files.
- **Gemini drafts the animations,** and the writer corrects and integrates them. The writer (Opus) draws one alone only if Gemini gives no usable draft, and says so in the card's summary.
- **The style to follow** is `content/m10/visuals/seven-datagrams.html`. Things are cards that move between fixed, named places, and a visible border separates what really happened from what the program can know. The picture shows only the present state, with the values as labelled fields, instead of a diagram that fills up with arrows. Each step gets one or two short sentences that say what happened, and the conclusion comes at the last step. Default times, chosen by Mike: a movement takes 1.1 to 1.6 seconds, and under Play the reader then gets 2.5 seconds to read, or 3.5 seconds after a step that needs more thought.
- **Videos:** none for now. Later only real clips of the wired board, never generated or simulated ones.

## tutorial.md (1,200–2,000 words)
Build one useful program together, in 4–7 numbered steps. Every step: goal → code to add → run it → what you should see → why. The student ends with a working program, and at least one step uses the breadboard (or `NK_SIM=1` without it). It rehearses the skills of the lab without giving the lab away.

## lab.md (600–1,100 words)
Sections: Goal · What you already have · Requirements (numbered, testable) · Suggested path (order to do the TODOs) · Hints (each in `<details>`, from gentle to strong) · Test it (`./check.sh NN`) · On the bench (try it on real hardware) · Stretch goals. Everything needed to pass must have been taught in this module or earlier. State exact edge-case behaviour the tests check; a hidden requirement is a bug.

## lab-review.md (1,000–1,800 words)
Walk through the solution TODO by TODO: the code, the reasoning, a wrong version people commonly write and how the tests catch it, then what this header will be used for in later modules. Show the full solution code across the walkthrough.

## quiz.json
12 items: `{"id":1,"kind":"concept|applied|course","q":"…","options":["…","…","…","…"],"answer":0,"explain":"…"}`. 4 concept (general knowledge taught here), 4 applied (trace this code/bytes/output, find the bug), 4 course (only answerable from THIS module's specifics: our API's behaviour, our pins, our tutorial's design decisions). Vary the answer index. Distractors plausible and of similar length. Don't refer to options by position. Blind test: a small model that has NOT read the module will take this quiz, and should score 6/12 or less. So the right option must not be the longest or most careful one, distractors must be what a competent person who skipped the module would choose, and the course questions must turn on facts only this module settles.

## Quality bar
- Written Pi-first: commands, paths and prompts assume the student is SSHed into the Pi 4B (`pi@sentinel:~/course/code $`) with the breadboard attached. Simulation is mentioned once per module, in a short note.
- Correctness first. Run every demo you can; compile everything. Check man pages when unsure. Never invent output.
- Match the canonical header behaviour exactly. If a canonical header has a bug, fix it in `code/netkit/include/nk/` only if it is YOUR module's header, keep the contract, and say so in your report.
- Raspberry Pi OS is Debian 13: networking is managed by NetworkManager (`nmcli`), config is `/boot/firmware/config.txt`, sysfs GPIO is gone, use libgpiod 2.x CLI syntax (`gpioset -c gpiochip0 17=1` holds the line until Ctrl-C).
- Tell the student which user/group/sudo each hardware or raw-network step needs. Security-relevant steps only target the student's own machines and network.
- No filler, no hype, no "simply"/"just". Short sentences. Explain why before how. Never say "as an AI". No emoji.
- Don't reproduce text from books, articles or datasheets; explain in your own words.
- Say "module 07", never "last week" or "the previous video".

## Your final report (under 150 words)
Files written, word count, check.sh results for starter/solution/SAN, any canonical header fix, anything you couldn't verify without a Pi.

**No web tools.** Do not call WebFetch or WebSearch: each asks the course owner for permission and stops the build. Work from the repo, man pages and what you know; list anything that should be checked against an outside source in your report.
