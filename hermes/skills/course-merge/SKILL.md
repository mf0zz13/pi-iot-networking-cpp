---
name: course-merge
description: "Merge a finished module after the ready gate and report to Mike."
version: 1.0.0
platforms: [linux]
metadata:
  hermes:
    tags: [course]
    category: course
---

# Merge

1. `python3 hermes/scripts/pipeline.py merge NN`. It runs the ready gate, merges, tests on main, pushes and rebuilds the site.
2. If it refuses, don't merge by hand. Read which check failed and block the card with that check and the card that should have dealt with it.
3. After it succeeds, update `STATUS.md` on main: move the module to ready, delete points that are done, add what `not_checked` in `qa/bench/mNN.json` still lists. Commit and push.
4. If this was the last module of a part, run `pipeline.py part "Part N"`.
5. Start the next one: `pipeline.py next`.

## Finish the card
`kanban_complete` with a message for a phone screen, at most six lines: module and title, blind score → score after reading, whether the new task was passed before and after, the most important thing the review caught, what Mike still has to look at.
