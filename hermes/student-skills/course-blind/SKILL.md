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
4. `kanban_complete` with: how many answers were guesses, and whether you think the task is solved.
