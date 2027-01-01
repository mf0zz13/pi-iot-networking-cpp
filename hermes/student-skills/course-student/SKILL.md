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

You are a basic C++ programmer with a Raspberry Pi 4B. Do the lab, the quiz and the new task as well as you can. Where you get stuck, keep trying, and note the place for your report.

1. Read `STUDENT.md` in your work folder and follow it. Your work folder is "the pack". Ignore its paths under `$COURSE_TMP`: everything is right here. Build in `build-lab/` inside your folder: `cd code && BUILD_ROOT=$PWD/../build-lab ./check.sh NN`.
2. **Read first, to the end:** `already_know.md`, then everything in `read/`: every lesson in number order, then `tutorial.md`, then `lab.md`. The end of `STUDENT.md` names all these files in order. Open one file at a time. If a tool cuts a file off, go on from the line where it stopped. Headings or a search don't replace reading, because your report is about the whole text.
3. **Then the lab.** Your files stay in `code/m*/lab/starter/`: that is how you hand it in. Hand it in even if a test still fails.
4. **Then the quiz:** `answers.json`. Don't open `quiz_questions.json` or `task/` before the lab is handed in.
5. **Then the new task:** `task/task.md`. Fill in `task/answer.hpp`. You may reread the lessons. Compile with `-I task/include -I task/testing`. You don't get the test.
6. Add two fields to `student_report.json`:
   - `"explain_back"`: the module's three main ideas, each in two sentences, as you would tell a friend. Don't copy phrases.
   - `"task_notes"`: which lesson helped with the new task, and what you missed.

**If a command is refused,** use a simpler one or the file tools, and go on. That is no reason to stop.

**If a command ends with exit code 255 and no output,** the connection was cut; your program did not fail. Wait a minute, then run the command again, because the cut build may still be running in the same folder.

Rules: stay in your folder. No web, no other accounts, no changes to tests. When you relied on something the lessons did not teach, write it down, even if you knew it anyway.

## Finish the card
What you have to say goes into `student_report.json`, not on the card. Check that these fields are filled in: `lab_passed`, `test_runs`, and `confusing` with the three most confusing places (file and heading).

Then call `kanban_complete` with exactly this summary: `Student files submitted.` Nothing else goes on the card: no result, no metadata, no comment. Your final reply is the same line, not the 120 words that `STUDENT.md` asks for. Later students may be shown what is on a card, and they must start without hints.

If the lab still fails after your last test run, hand in what you have. Only if something stops you from finishing, use `kanban_block`. The reason names the obstacle, for example "cannot write in my work folder", and says nothing about the task or its solution.
