---
name: course-exam
description: "Set a hidden transfer task for a module and prepare the students' sealed rooms."
version: 1.0.0
platforms: [linux]
metadata:
  hermes:
    tags: [course]
    category: course
---

# Set the hidden task

The lab shows whether a student can follow the module. Your task shows whether the idea carried over to a problem they have not seen.

## Make the task
In the hidden task folder named on the card, write:

| File | Content |
|---|---|
| `task.md` | The problem in under 250 words: situation, exact function or class to write, rules, two examples. No hint which lesson applies. |
| `starter/answer.hpp` | Declarations with empty bodies that compile. |
| `reference/answer.hpp` | Your own correct answer. |
| `hidden_test.cpp` | `#include "answer.hpp"` and `<nktest.hpp>`; 5 to 10 checks, offline, under 5 seconds. |

Rules:
- It needs the module's central idea in a new setting. Reworded lab requirements don't count.
- Use only what this module and earlier ones taught. Check `introduces` in every earlier `meta.json`.
- Someone who knows C++ but skipped the module should fail at least one check for a reason the module explains.
- 20 to 40 lines of answer. No hardware.

## Prepare the rooms
```
python3 hermes/scripts/box.py exam-check NN
python3 hermes/scripts/box.py pack NN
```
Both must succeed. The second one fills the sealed rooms from the current state of the module.

Leave the task's files alone afterwards. If they were touched but not changed (copied back, for example), `python3 hermes/scripts/evidence.py attest NN` confirms it. If the task changed, pack again: the students need a fresh start.

## Finish the card
`kanban_complete` with one sentence: which idea the task tests. Don't describe the task: summaries are visible to the writer.
