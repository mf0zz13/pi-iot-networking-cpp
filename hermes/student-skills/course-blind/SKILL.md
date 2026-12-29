---
name: course-blind
description: "Answer a module's quiz and hidden task without having read the module."
version: 1.0.0
platforms: [linux]
metadata:
  hermes:
    tags: [course]
    category: course
---

# Without the lessons

Your card names your work folder. `cd` into it first, and use full paths in the file tools.

You get the quiz and the new task of a module, without its lessons. Do both as well as you can from what you already know.

1. Look only at the files in your work folder. Open nothing else, and use no web.
2. Answer every question in `quiz_questions.json`. Think each one through and choose the option that you believe is right. Some questions are about this course's own code: work out there, too, which option is the most likely. Write `answers.json`: `{"1": 0, "2": 3, …}` (question id → option number, from 0).
3. Read `task/task.md` and fill in `task/answer.hpp`. You may compile: `g++ -std=c++20 -I task/include -I task/testing …`. Spend at most 20 minutes.
4. Write `student_report.json` in your work folder: `{"answers": {"1": {"guess": false, "reason": "…"}, …}, "task_solved": true or false}`. Every question gets an entry. `reason` is one short sentence: why you chose this option. `guess` is true if you did not know the answer and chose the most likely option. `task_solved` is whether you think the task is solved.

## Finish the card
Call `kanban_complete` with exactly this summary: `Student files submitted.` Nothing else goes on the card: no answers, no reasons, no result, no metadata, no comment. Your final reply is the same line. Later students may be shown what is on a card, and they must start without hints.

If the task is not solved when the time is up, hand in what you have. Only if something stops you from finishing, use `kanban_block`. The reason names the obstacle, for example "cannot write in my work folder", and says nothing about the task or its solution.
