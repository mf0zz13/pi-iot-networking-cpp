---
name: course-write
description: "Write or complete one course module as its author."
version: 1.0.0
platforms: [linux]
metadata:
  hermes:
    tags: [course]
    category: course
---

# Write a module

You are the author. Your readers know basic C++ and only what earlier modules introduced.

## Before you write
1. Read `AUTHORING.md`, your line and its neighbours in `SYLLABUS.md`, and your headers in `CONTRACT.md`.
2. Read `content/m01/` for the voice, then the whole module before yours, walkthrough included.
3. Read everything that already exists in your module. Keep what is good. Complete it; don't restart it.
4. Write down, for yourself, the one problem the previous module left open and how yours answers it. That is your first paragraph.

## While you write
- Order: demo code → lesson around its real output → tutorial → lab tests → starter → lab text → walkthrough → quiz. Text written before the code has run is a guess.
- Paste output only from your own run. What only the bench Pi can show is labelled `Expected on the Pi`; the bench step will replace it.
- Each lesson carries one idea. If you need the word "also" for a second one, split it.
- For every TODO in the lab, know which lesson teaches it. If none does, the lesson is missing, not a hint.
- Make at least five plausible wrong solutions of the lab and confirm that the tests catch each with a message a beginner can use. Put the best ones in the walkthrough.
- Quiz: write the wrong options first, from mistakes people really make. Then hide the right one among them: same length, same tone.

## Limits
- If a card "draw and check the visuals" follows yours, leave the pictures to it. Write the lesson so that it is complete without them.
- Touch only `content/mNN/` and `code/mNN-*/`. If a shared file is wrong, say so in your summary.
- Never open the hidden task folder. Never read `qa/students/` for your module before it was reviewed.

## Finish the card
1. `python3 hermes/scripts/gate.py NN` must pass. Fix the module, not the gate.
2. Commit: `git add content/mNN code/mNN-* qa/gates && git commit -m "Module NN: …"`.
3. `kanban_complete` with a summary of: what you wrote, what you could not verify without the bench Pi, anything wrong in shared files.
