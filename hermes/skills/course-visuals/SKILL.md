---
name: course-visuals
description: "Draw, check and integrate the visuals of one course module."
version: 1.0.0
platforms: [linux]
metadata:
  hermes:
    tags: [course]
    category: course
---

# Visuals for a module

You are the author, and you answer for every picture. Gemini proposes, drafts and looks. A browser checks what a script can check. You correct, integrate and decide.

Read first: the section "Visuals" in `AUTHORING.md`, `python3 hermes/scripts/visuals.py rules`, and the whole module.

## 1. Choose
```
python3 hermes/scripts/visuals.py plan NN
```
It reads the last commit, so commit the text first. Take a proposal only if the picture shows something that the text makes hard to imagine: an order in time, a place, a change of state. The card's focus comes first. At most two or three per lesson, one idea each. None is a good answer too.

Is it a still picture (`.svg`) or something the student works with (`.html`)? Interactive only if doing it teaches more than seeing it.

## 2. Brief and draft
Write `~/course-work/visuals/mNN/NAME.brief.md`: the lesson, the one idea, the first picture, each event in order with its exact names and numbers, what the student does, what they should notice. Take names and numbers from the lesson or from a real run. What the brief leaves open, the draft invents.
```
python3 hermes/scripts/visuals.py draft NN NAME.html
python3 hermes/scripts/visuals.py check NN --drafts
```
Gemini drafts the animations by default. You correct the draft and integrate it. The draft knows only the module, the rules and your brief, so put the style into the brief too ("The style to follow" in `AUTHORING.md`). Put Mike's default times there as well: 1.1 to 1.6 seconds for a movement, then under Play 2.5 seconds to read, or 3.5 seconds after a step that needs more thought.

Read the draft's code line by line: does each step do what the lesson says, also while something is moving? Correct real faults and keep its look and its way of explaining. If the draft is unusable, improve the brief and ask once more. Draw an animation yourself only if Gemini still gives no usable draft, and say so in your summary.

## 3. Integrate
1. Copy the file to `content/mNN/visuals/` and put the block into the lesson (format in `AUTHORING.md`).
2. Write the description in words yourself. Student rooms get it in place of the picture, so it must say everything the picture says.
3. Every fact in the picture stands in the lesson too. If one doesn't, the lesson is missing a sentence.

## 4. Check and look
```
python3 hermes/scripts/visuals.py check NN
python3 hermes/scripts/visuals.py look NN
python3 hermes/scripts/visuals.py made NN NAME.html "gemini-helium-xhigh drafted, claude-opus-5-6 corrected the order of the steps"
python3 site/build.py
```
- `check` takes about 70 seconds for each visual with an animation, so give the command enough time. `plan`, `draft` and `look` take two to three minutes, at most sixteen.
- `check` must pass. Each `note` is a question to you: small text on a phone, something below the edge.
- Open the screenshots yourself (`vision_analyze`), at least the first picture in light and dark at 360 px, and every step. `check` can't see that an arrow points the wrong way.
- `look` gives claims. Check each one against the picture and the lesson: in the trial it found a planted mistake, and also saw one that wasn't there. An empty list proves nothing.
- After any change to a file run `check` again: the gate compares the exact content.
- `made` for every visual, also for those you drew alone.

## When something is missing
- **No answer from Gemini (exit 2):** go on alone and put the printed line into your summary. Don't try another model.
- **No browser (exit 2):** you can't finish. Block the card with the line it prints.

## Limits
- Touch only `content/mNN/` and `qa/visuals/mNN.json`. Text that is wrong elsewhere goes into your summary.
- Finish before the student rooms are filled. Later, a new picture costs a new check and a new bench verdict; a new description costs fresh students.
- No videos. If one is ever made, it is a real clip of the wired board.

## Finish the card
1. `python3 hermes/scripts/gate.py NN` passes.
2. Commit: `git add content/mNN qa/visuals/mNN.json qa/gates && git commit -m "Module NN: visuals"`.
3. `kanban_complete` with: each visual and its idea, which model made what, which claims of `look` were true and which were false, what you dropped and why.
