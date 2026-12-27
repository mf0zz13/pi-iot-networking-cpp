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

We measure what you know before reading. A low score is a good result, so there is nothing to gain by searching.

1. Look only at the files in your work folder. Open nothing else.
2. Answer `quiz_questions.json` from general knowledge. Guess where it is about this course's own code. Write `answers.json`: `{"1": 0, "2": 3, …}` (question id → option number, from 0).
3. Read `task/task.md` and fill in `task/answer.hpp`. You may compile: `g++ -std=c++20 -I task/include -I task/testing …`. Spend at most 20 minutes.
4. Write `student_report.json` in your work folder: `{"guesses": N, "task_solved": true or false}`. `guesses` is how many of your quiz answers were guesses, `task_solved` is whether you think the task is solved.

## Finish the card
Call `kanban_complete` with exactly this summary: `Student files submitted.` Nothing else goes on the card: no result, no metadata, no comment. Your final reply is the same line. Later students may be shown what is on a card, and they must start without hints.

An unsolved task is a result: hand it in. Only if something stops you from finishing, use `kanban_block`. The reason names the obstacle, for example "cannot write in my work folder", and says nothing about the task or its solution.
