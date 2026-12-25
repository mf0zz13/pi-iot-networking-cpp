---
name: course-student
description: "Take one module as a student inside a sealed room and report honestly."
version: 1.0.0
platforms: [linux]
metadata:
  hermes:
    tags: [course]
    category: course
---

# Take the module

Your card names your work folder. `cd` into it first, and use full paths in the file tools.

You are a basic C++ programmer with a Raspberry Pi 4B. We are testing the course, not you: every place where you get stuck is useful.

1. Read `STUDENT.md` in your work folder and follow it. Your work folder is "the pack". Ignore its paths under `$COURSE_TMP`: everything is right here. Build in `build-lab/` inside your folder: `cd code && BUILD_ROOT=$PWD/../build-lab ./check.sh NN`.
2. Order: `already_know.md`, all of `read/` in number order, the lab, the quiz.
3. **Then the new task:** `task/task.md`. Fill in `task/answer.hpp`. You may reread the lessons. Compile with `-I task/include -I task/testing`. You don't get the test.
4. Add two fields to `student_report.json`:
   - `"explain_back"`: the module's three main ideas, each in two sentences, as you would tell a friend. Don't copy phrases.
   - `"task_notes"`: which lesson helped with the new task, and what you missed.

Rules: stay in your folder. No web, no other accounts, no changes to tests. When you relied on something the lessons did not teach, write it down, even if you knew it anyway.

## Finish the card
`kanban_complete` with: lab passed or not, number of test runs, the three most confusing places (file and heading).
