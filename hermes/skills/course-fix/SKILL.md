---
name: course-fix
description: "Close a reviewer's findings on a module, or dispute them with evidence."
version: 1.0.0
platforms: [linux]
metadata:
  hermes:
    tags: [course]
    category: course
---

# Fix the findings

`qa/findings/mNN.json` is your work list. Take blockers first.

For each finding:
1. **Reproduce it.** If you can't, set `"status": "disputed"` and put what you ran, with its output, in `"response"`. Being wrong is normal on both sides; giving in without evidence helps nobody.
2. **Find the cause.** A student's confusion in the lab usually starts two lessons earlier. Fix it there.
3. **Fix it everywhere.** The same code often stands in the lesson, the demo, the starter, the solution and the walkthrough. `grep` before you say it is done.
4. Set `"status": "fixed"` and describe the change in `"response"`. You never set `closed`: the checker does.

Also read `qa/students/mNN-*.json` for anything the reviewer passed over.

Don't:
- rewrite passages nobody complained about,
- repair a lab by giving the answer away in a hint,
- change ports, topics, file formats or header interfaces that later modules use. If one must change, stop and block the card with the list of modules affected.

## Finish the card
1. `python3 hermes/scripts/gate.py NN` passes.
2. Commit.
3. `kanban_request_review` with `reviewer: "course-checker"` and a summary per finding. Don't call `kanban_complete`.
