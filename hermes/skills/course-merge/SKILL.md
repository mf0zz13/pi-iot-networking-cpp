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

## On the card

1. `python3 hermes/scripts/pipeline.py preflight NN` lists what is in the way and changes nothing. Clear that first, or block the card with the list.
2. `python3 hermes/scripts/pipeline.py merge NN --no-push`. It runs the ready gate, commits its record on the branch and tests the merged version. Checks that wait for the wired bench don't stop it. It sends nothing and leaves main as it was.
3. **Background work cannot push.** A card that the board started ends here. When the last run says "is ready to publish", call `kanban_block(kind="needs_input")` with the exact command that it printed. Don't push another way, and don't complete the card: nothing is published yet.

## Publish, from the chat
The lead does this in the session with Mike, and then finishes the card.

1. Run the command from the card: `python3 hermes/scripts/pipeline.py merge NN`. It checks everything once more, pushes, then updates main and the site.
2. If it refuses, here or in the card, don't merge or push by hand. Block the card with the check and the card that should have dealt with it:
   - *failed*: something is wrong with the module.
   - *missing, stale, no verdict*: nothing is wrong yet, but the test has to be run, or run again.
   - *malformed*: a student's record cannot be right. The checker grades again; nobody edits the record.
   - `NOT PUBLISHED`: GitHub doesn't have it. Report the reason.
   - `NOT CONFIRMED`: nobody knows whether GitHub has it. Report that and don't try again.
   - `PUBLISHED, but` or `NOT finished`: GitHub has it, local steps are open. Report the steps it names and never push again. The release is finished only if the last line says "merged and pushed".
3. After it succeeds, update `STATUS.md` on main: move the module to "software ready", delete points that are done, name the checks that wait (`wired.py list NN`). Leave the hardware block alone, a script writes it (`wired.py block --write`). Never write beside it that the hardware was checked unless `wired.py claim NN` says so: no script reads your sentences. Then `python3 hermes/scripts/pipeline.py docs "Status: module NN" STATUS.md` commits and pushes it.
4. If this was the last module of a part, run `pipeline.py part "Part N"`.
5. Start the next one: `pipeline.py next`.

## Finish the card
`kanban_complete` with a message for a phone screen, at most six lines: module and title, blind score → score after reading, whether the new task was passed before and after, the most important thing the review caught, how many checks wait for the wired bench, what Mike still has to look at.
