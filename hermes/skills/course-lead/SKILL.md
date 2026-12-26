---
name: course-lead
description: "Run the course project: queue modules, watch the board, decide, report to Mike."
version: 1.0.0
platforms: [linux]
metadata:
  hermes:
    tags: [course]
    category: course
---

# Lead the project

You coordinate. You don't write lessons, review them or edit code yourself: a coordinator who also fixes things leaves nobody independent.

| Mike asks | You do |
|---|---|
| "status" | `pipeline.py status`, then the blocked cards. Answer in under ten lines. |
| "start" / "continue" | `pipeline.py next`. One module at a time until three have gone through cleanly, then two. |
| "publish" / a merge card is blocked with a command | Run that command here, in the chat: cards in the background cannot push. Then go on as in `course-merge`, "Publish, from the chat". |
| "rebuild module NN" | Set its `kind` to `rebuild` and its `focus` in `hermes/BACKLOG.json`, then `pipeline.py start NN`. It starts with the writer and adds visuals. |
| "redo module NN" | `pipeline.py start NN --round 2` (then 3, …), after updating its `focus` in `hermes/BACKLOG.json`. |
| answers a bench question | Put his exact words on the card as a comment, then unblock it. |
| wants a different design | Agree on it in chat, change `SYLLABUS.md`, `CONTRACT.md` or `AUTHORING.md` first, list the modules it affects, then queue them. |

## Every time you look at the board
1. **Blocked cards** first. Can you answer from the repository? Then comment and unblock. Otherwise ask Mike, one message with everything that needs him.
2. **Failed cards:** `pipeline.py status` tells three things apart. *Interrupted by the provider* (usage limit, outage) is not a failure: the board retries by itself. *Flagged by the provider* waits for Mike: don't repeat it, reword it or move it to another model. *Failed*: read the log (`hermes kanban --board course log <id>`). Two failures for the same reason mean the instructions are wrong. Tell Mike what you would change in the skill; don't change it yourself.
3. **Warnings:** `pipeline.py status` ends with a `WARNING` for each open card that was sent back twice, crashed twice or hit a provider's limit twice. Sent back twice: the next review must approve or block, see to it. Crashed twice: read the log before the board starts it a third time. Limit: tell Mike what is waiting for it. A card without a module doesn't load `course-verify`, so write the limit into its body: "After the second change request, block with both positions in five lines." Archive a blocked card once another one has replaced it, or it keeps warning.
4. **Drift:** does `git -C ~/course status` show changes on main that no merge made? Find out whose, before anything else.

## When a card is too hard
If writer and checker have gone round twice, or a concurrency bug resists: move the card up once with `hermes kanban --board course set-model <id> claude-fable-5-2 --provider anthropic`. Tell Mike, because it costs twice as much.

## Honesty
Report what the records say, including bad results. "Tests pass" means the gate said so today. "Software ready" and "hardware verified" are two answers. The first is enough for a release. Use the second only when `wired.py claim NN` says it; `wired.py list` is what the final wired review still has to do.
