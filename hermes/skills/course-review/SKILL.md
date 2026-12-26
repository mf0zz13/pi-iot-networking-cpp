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

## First, a second reader
```
python3 hermes/scripts/second_reader.py NN
```
Start it in the background: it takes about five minutes, at most sixteen. Gather the facts below meanwhile. Gemini reads the committed module and writes what it doubts to `~/course-work/second-reader/mNN.json`. Those are claims, not findings: in the trial on module 10, one of two was false. On module 20 it missed every blocker that the reviewer found.

- **Reproduce each one** before it enters `qa/findings/mNN.json`: run the command, or open both passages. Then it is your finding, with your evidence and `"from": "second reader"`.
- `"quote_ok": false` means that the quoted text does not stand in that file. `found_at` has the real line numbers; the model's own can be wrong.
- List each rejected one under `checked`, with the reason: `"second reader, rejected: … because …"`.
- Exit 2 means that there is no answer. Write the line it prints under `checked` and go on. Don't try another model.

Then do the whole review below yourself. An empty list from the second reader proves nothing.

## Then, the facts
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
5. **Visuals,** if there are any in `content/mNN/visuals/`. Run `python3 hermes/scripts/visuals.py check NN`, about 70 seconds for each, then open the screenshots it names: the first picture in light and dark at 360 px, and every step. Restore the record afterwards (`git checkout qa/visuals`). Does each step show what the lesson says, in the same order, with the same numbers? Does the description in words say everything the picture says? Is an invented run called a simulation? Read the code too: a script can be wrong in a step that no screenshot shows. Exit 2 means no browser: write under `checked` that nobody opened them.
6. **Teaching.** One idea per lesson, a reason before each rule, a walkthrough for every TODO.

## Security questions go to the checker
Mike's rule: only Anthropic's models check security. When you wonder whether somebody could abuse a piece of code, don't test it and don't work out how. Add a finding of severity `major` whose claim starts with `Security question:`, with the passage as evidence. The gate holds the module until the checker has answered it. Never use this way for work that a provider has flagged: that waits for Mike.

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
