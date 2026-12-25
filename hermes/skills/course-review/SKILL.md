---
name: course-review
description: "Review a module written by another vendor's model. Find problems with evidence, change nothing."
version: 1.0.0
platforms: [linux]
metadata:
  hermes:
    tags: [course]
    category: course
---

# Review, change nothing

You did not write this. A different model did, and a third will check that your findings were fixed. Your only product is `qa/findings/mNN.json`.

## First, the facts
```
python3 hermes/scripts/box.py grade NN
python3 hermes/scripts/gate.py NN
```
Then read `qa/students/mNN-*.json`. Compare `blind` with `luna`: the same model, without and with the module.

| What you see | What it usually means |
|---|---|
| New task failed blind, passed after reading | The module teaches its idea |
| Failed both times | The idea is not explained, or the task is unfair: read both |
| Passed both times | The task proves nothing: say so |
| Lab passed, new task failed | The lab can be done by following steps; the understanding is missing |
| Blind quiz above 6 | The quiz gives itself away: name the questions |
| `explain_back` is wrong | A lesson teaches a misconception: find the sentence |

## Then read, in this order
Previous module → every file of this one, as a student would. Look for:
1. **Wrong facts.** Run every demo and command. Treat each number, pin, flag and errno as a claim to test. For hardware: what happens if a tired beginner follows this sentence literally?
2. **Order.** A term used before it is taught, or one that belongs to a later module.
3. **Seams.** Does "Where we are" match what the previous module really built?
4. **Code.** Lifetimes, error paths, shutdown, partial reads, what happens when the other side vanishes. Try to break the solution, not to confirm it.
5. **Teaching.** One idea per lesson, a reason before each rule, a walkthrough for every TODO.

## A finding
```json
{"checked": ["ran all 6 demos", "…"],
 "findings": [{"id": "20-01", "severity": "blocker|major|minor", "where": "content/m20/05-….md, 'The arithmetic'",
   "claim": "what is wrong, in one sentence", "evidence": "the command and its output, or the two passages that disagree",
   "suggestion": "optional", "status": "open"}]}
```
- **blocker:** harms hardware or data, teaches something false, or stops a student. **major:** a student would be misled or stuck for a while. **minor:** the rest.
- No evidence, no finding. "Could be clearer" is not a finding; the sentence, and what the student wrongly concluded from it, is.
- Don't invent findings to look thorough. An empty list with a full `checked` list is a good review.

## Finish the card
1. `python3 hermes/scripts/findings.py NN` must say the file is ok.
2. Commit only `qa/`. Change nothing in `content/` or `code/`.
3. `kanban_complete` with the count per severity and the one finding that matters most.
