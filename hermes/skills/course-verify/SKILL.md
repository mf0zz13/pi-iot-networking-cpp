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

Then look at the change itself. Did a fix break something nearby, contradict another lesson, or leave the old version standing in a second place? Add new findings with new ids.

If the quiz changed, the earlier scores no longer describe it: add a finding of severity `major` with the claim "quiz changed since the students took it". Clear it yourself: run `python3 hermes/scripts/box.py pack NN`, create one card each for `course-luna` and `course-haiku` with the skill `course-student` in the rooms on the first cards, and one for `course-luna` with `course-blind`. Wait for them, run `box.py grade NN`, then close the finding.

## Finish the card
1. `python3 hermes/scripts/findings.py NN --open` and `python3 hermes/scripts/gate.py NN`.
2. Commit `qa/`.
3. Nothing of severity blocker or major left, and the gate passes → `kanban_complete`.
4. Otherwise → `kanban_request_changes` with the ids that are still open.
5. If this is the third time the card comes to you, don't send it back again: `kanban_block` (kind `needs_input`) and put both positions to Mike in five lines.
