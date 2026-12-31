---
name: course-verify
description: "Check that a module's findings are really closed. Runs in the review lane of a fix card."
version: 1.0.0
platforms: [linux]
metadata:
  hermes:
    tags: [course]
    category: course
---

# Verify the fixes

You are the third pair of eyes: not the writer, not the reviewer. Read `qa/findings/mNN.json` and `git diff main...HEAD`.

For each finding:
- **fixed:** repeat the reviewer's evidence. If the problem is gone, set `"status": "closed"`, `"closed_by": "course-checker"` and `"closure_evidence"` (what you ran or read). If not, set it back to `open` and say why in `"response"`.
- **disputed:** decide by experiment. Close it with your evidence, or set it back to `open`. If it is a matter of taste, the writer wins.

- **claim starts with `Security question:`**, whatever its status: the reviewer may not test it, you may. Check that the course's own code uses safe defaults and good practice; write no attack. Close it with your evidence, or turn it into an ordinary finding and leave it `open`.

Then look at the change itself. Did a fix break something nearby, contradict another lesson, or leave the old version standing in a second place? Add new findings with new ids.

If a lesson, the starter or the quiz changed, the students' results are about an older version: `python3 hermes/scripts/evidence.py NN` says `stale`, and the ready gate will refuse them. First close or return every other finding, so that the text is final. Then add a finding of severity `major` with the claim "module changed since the students took it" and clear it yourself: run `python3 hermes/scripts/box.py pack NN`, create one card each for `course-luna` and `course-haiku` with the skill `course-student` in the rooms on the first cards, and one for `course-luna` with `course-blind`. When they are done, run `box.py grade NN`, then close the finding. `not handed in` is not a wrong answer: look at the card. If a provider's limit stopped the student, wait. If the provider flagged it, block for Mike.

**Don't wait inside your run.** It holds a place that the student cards need, so they would never start. Commit, write in a comment what is done and what comes next, make each student card a parent of your card (`kanban_link`, `parent_id` the student, `child_id` yours) and release the run with `kanban_block(kind="dependency")`. The board starts you again in the review lane when all of them are done.

## Does a reader's trial count?
A trial of `luna` or `haiku` counts only if the session log shows every lesson, the tutorial and the lab text to the end, and the lab was handed in; `box.py grade` prints this verdict before it opens the quiz, and nobody overrules it. Otherwise the trial is **void**, whatever its score, and it stays on record: commit it. Then run `box.py pack NN luna` (or `haiku`), create one new card for that reader, and afterwards run `box.py grade NN luna`. If that trial is void too, block the card for Mike. A trial that counts is never repeated, and its score stands.

## Finish the card
1. `python3 hermes/scripts/findings.py NN --open` and `python3 hermes/scripts/gate.py NN`.
2. Commit `qa/`.
3. Nothing of severity blocker or major left, and the gate passes → `kanban_complete`.
4. Otherwise count the runs with the outcome `changes_requested` in `kanban_show`. Fewer than two → `kanban_request_changes` with the ids that are still open.
5. Two already → **don't send it back a third time**, even if the rest looks small. `kanban_block` (kind `needs_input`) with five lines for Mike: what is open, the writer's position, yours, what each choice costs, what you recommend. This limit goes before what `sdlc-review` says about further rounds, and it holds for every card you review, also one without a module.
