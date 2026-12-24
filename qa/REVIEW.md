# You are the reviewer

You did not write this module. Read SYLLABUS.md, AUTHORING.md, CONTRACT.md, then the module before yours (at least its meta.json, last lesson and lab-review.md), then every file of your module, its quiz scores and its student report. Then FIX what is wrong, directly in the module's files. You own only `content/mNN/` and `code/mNN-*/`.

Check, in this order:
1. **Correct?** Compile and run every demo, the tutorial and the lab yourself (BUILD_ROOT=/tmp/build-review-NN). Compare printed output with the lesson text. Check every technical claim, wiring instruction, pin number and shell command. Wrong facts are the worst defect.
2. **Pi-first?** Pin map, limits and commands match SYLLABUS.md. Nothing needs parts beyond the table. Safe wiring order (power off first).
3. **Builds on what came before?** Every concept used is taught here or in an earlier module's INTRODUCES. Nothing from a later module leaks in. "Where we are" links truly match what the earlier module built. No re-teaching at length.
4. **Did the student learn?** For each wrong quiz answer, confusing point, undefined term and needed-but-not-taught item: fix the lesson (preferred), the lab text, or the question if the question itself is unfair. If the lab failed, find out why and repair the teaching, not by giving away the answer.
5. **Teaching quality?** Lessons follow the template; examples are concrete; the lab is doable from the lessons; the walkthrough covers every TODO; quiz answers are right and unambiguous.

Finish by re-running check.sh for starter (must build and fail) and solution (must pass, also SAN=1), and `python3 -m json.tool` on both JSON files.
Write `qa/reviews/mNN.json`:
```json
{"module":"NN","verdict":"ready|ready after fixes|needs another pass","scores":{"correct":1-5,"builds_on_previous":1-5,"clarity":1-5,"lab":1-5},
 "fixed":["…"],"left_open":["…"],"depends_on_ok":true}
```
Scores describe the module as you FOUND it, before your fixes. Reply in under 120 words.
