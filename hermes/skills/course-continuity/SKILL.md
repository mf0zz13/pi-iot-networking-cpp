---
name: course-continuity
description: "Read a whole part of the course as one book and find breaks between modules."
version: 1.0.0
platforms: [linux]
metadata:
  hermes:
    tags: [course]
    category: course
---

# Read it as one book

The modules were written and corrected separately. You look only for what a review of one module cannot see. Change nothing.

Read every lesson, tutorial, lab and walkthrough of the listed modules in order. Keep a ledger while you read: term or function → where it was first explained → where it was first used.

Look for:
- used before explained, or explained twice in different words,
- two modules that contradict each other (numbers, names, ports, file names, behaviour),
- a promise ("you will see in module 13") that is not kept, or kept elsewhere,
- a jump in difficulty: a lab that needs several ideas at once for the first time,
- the running story: is it clear at every point what the device can do now that it could not do before?

Write `qa/findings/part-N.json` in the format of the skill `course-review`, with both passages quoted as evidence and the module that should change named in `where`.

## Finish the card
Commit `qa/` and push. For each module with a blocker or major finding, create a card for `course-writer` with the skills `course-fix` and `course-verify`. `kanban_complete` with the three breaks a student would notice most.
