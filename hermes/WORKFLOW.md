# How the course gets made

## The idea in one paragraph
A module travels through a chain of cards on the Hermes kanban board. No model checks its own work, the reviewer comes from another company than the writer, a second reader from a third one, students work in a room without the answers, and the last word belongs to scripts and to a real Raspberry Pi.

## The chain

```text
 write ─► visuals ─► hidden task ─┬─► blind student ──┐
 (finish,  (rebuild               ├─► student Luna ───┼─► review ─► fix ◄─► verify ─► bench Pi ─► merge
 rebuild)   only)                 └─► student Haiku ──┘   finds     fixes    closes    real       gate
                                                          only               or sends  hardware   + push
                                                                             back
```

`kind` in `BACKLOG.json` decides where a module starts:

| Kind | For | Starts with | Visuals |
|---|---|---|---|
| `audit` | a module that is written | the hidden task | no step for them |
| `finish` | a module that is unfinished | write | no step for them |
| `rebuild` | a module that is judged and written again as a whole | write | after write. The hidden task waits for them, because the rooms get their descriptions |

| Step | Role | Model | Why this one |
|---|---|---|---|
| Write, visuals, fix | `course-writer` | Claude Opus 5.6, high | Leads the independent coding tests we found, and wrote modules 01-22, so the voice stays the same |
| Review, continuity | `course-reviewer` | GPT-6.3 Astra, high | Strongest model from the other vendor: it doesn't share the writer's blind spots. No content flag in its three reviews |
| Second reader | `second_reader.py`, no profile | Gemini Helium, xhigh | A third vendor. It only makes claims, and the reviewer reproduces them |
| Plans, drafts and looks at visuals | `visuals.py`, no profile | Gemini Helium, xhigh | Proposes and drafts, then compares the screenshots with the text. The writer picks, corrects and answers for the result |
| Hidden task, verify, bench | `course-checker` | Claude Sonnet 5.6, high | Careful tool work, and the security checks, which Mike gives only to Anthropic's models |
| Student, blind student | `course-luna` | GPT-6 Luna, low | Small and cheap: gets stuck where text is unclear |
| Second student | `course-haiku` | Claude Haiku 5.5, low | Same job, other vendor: different gaps in its knowledge |
| Coordinate | `course-lead` | Claude Opus 5.6, medium | Runs scripts, decides what comes next, talks to Mike |
| Hard cases, by hand | any card | Claude Fable 5.2 | Costs twice Opus. Only when a card failed twice |

**Gemini adds to the review and does not replace it.** Three models read the same original version of module 20:

| Reader | Time | Reported | What came of it |
|---|---|---|---|
| GPT-6.3 Astra, the reviewer | | 24 findings, blockers among them | the review |
| Gemini Helium, xhigh | 318 s | 6, all minor, every quote correct | 3 are also in Astra's list (20-15, 20-16, 20-17), 2 more hold when the passages are compared, 1 was not checked |
| Gemini 4 Hydrogen, xhigh | 390 s | 1 | it was real |

Neither Gemini model found any of the blockers. Helium found more in less time, so it is the default for both jobs. It stands in one place, `MODEL` in `scripts/gemini.py`; `--model` changes it for one call.

**Writer and checker now share a vendor, and so does the lead.** What the writer doesn't see, the checker may miss too. Four things stand against that: the Astra reviewer, the Gemini reader, the student Luna from OpenAI, and the scripts, which have no vendor. So the reviewer must not move to Anthropic as well.

To change a model, edit the table in `scripts/make_profiles.py` (for Gemini: `scripts/gemini.py`, nothing to run) and run `. ~/course-work/settings.sh && python3 hermes/scripts/make_profiles.py` in your own terminal. It changes only its own keys in each `config.yaml` and keeps a copy in the profile's `backups/make_profiles/`.

**These choices are a starting point.** Benchmarks measure coding, not teaching. After five modules, compare: how many findings per module were real, how many fixes came back, how students did on the hidden task. Change what the numbers don't support.

## What changed from the first round, and why

| First round | What went wrong | Now |
|---|---|---|
| Reviewer edited the text directly | Nobody checked the reviewer's own changes | Reviewer writes findings with evidence, writer fixes, a third role closes them |
| Writer and reviewer were the same model | Shared blind spots | Two vendors |
| Quiz score showed "learning" | The student knew 10 to 12 of 12 answers before reading | Same model with and without the lessons, plus a hidden task it has not seen |
| Students were told not to look around | Several listed the project folder anyway | Own Linux account that cannot read it |
| Everything ran on a PC | Hardware claims were predictions | The ordinary tests run on the real Pi before every merge. What needs wires waits in a register and is not claimed |
| Ten agents at once | Usage limits stopped all of them half-way, three times | Two at a time; the board waits and resumes by itself |
| Commits while others were writing | Half-finished edits and compiled files landed on main | One worktree per module, a commit hook, merge only through the gate |
| "Tests pass" was a sentence in a report | The first grader reported a pass without running a test | `gate.py` writes a record, and the merge reruns it |

## What changed after the first two days, and why

| Until 26 December | What went wrong | Now |
|---|---|---|
| Checker and lead on GPT-6.2 Sol | Of the checker's runs, 4 ended at a content flag and 11 at a usage limit. Modules 20 and 23 stood still | Checker on Claude Sonnet 5.6, lead on Claude Opus 5.6 |
| Preflight asked only whether a model answers | 6 more checker runs ended after a minute: the profile lacked the skill `sdlc-review`, which the board loads for every review. And the check found its word in its own question, so it passed even without an answer | Preflight loads that skill in both profiles that review, and asks something whose answer is not in the question |
| Nobody counted the rounds | One tooling card went round six times in a night | Two change requests at most, then the card is blocked with both positions. `pipeline.py status` warns |
| One reviewer | Gemini read module 10 as a trial: 247 s, about 2% of its weekly limit, two minor findings, one of them false | It reads before every review. A script checks its quotes, the reviewer reproduces its claims |
| `make_profiles.py` wrote `config.yaml` from scratch | It wiped the lead's Signal connection, plugins, toolsets, working folder and telemetry opt-out | It changes its own keys, keeps the rest, copies the old file first, and refuses to run inside a profile |

**The second reader works behind a wall.** `agy --sandbox` is not one: in a test it read a file outside its folder, and it ran a command outside its sandbox without asking. The hidden tasks and the keys lie on the same machine. So `gemini.py`, which `second_reader.py` and `visuals.py` share, lets the kernel close it off: it sees the exported modules or screenshots, the system's programs and its own sign-in, and no other files. It keeps the network, because its model is out there. If the wall can't be built, it doesn't run.

## Visuals
Still pictures and small interactive ones, for readers who learn by seeing. They are code in `content/mNN/visuals/`, not generated images, so that every label can be corrected. `AUTHORING.md` has the format, the skill `course-visuals` the steps.

| Who | Does |
|---|---|
| Gemini, `visuals.py plan`, `draft` | proposes places as JSON, writes a draft from the writer's brief into `~/course-work/visuals/mNN/`. Never into `content/` |
| The writer | picks, corrects, integrates, and writes the description in words |
| A browser, `visuals.py check` | opens each file at 360 and 1100 px, in light and dark, by touch and by keyboard, and with reduced motion. Fails on script errors, requests to the network, sideways scrolling, an empty picture, a movement that nobody started, and controls that don't do what they say. Writes `qa/visuals/mNN.json` |
| Gemini, `visuals.py look` | compares the screenshots with the lessons. Claims, not verdicts |
| The reviewer | opens them too |

The site puts each file into a frame without rights of its own: scripts run, but the policy blocks every request, and the frame can't reach the page around it. Students get the description in place of the picture, so a lesson that needs its picture fails with them.

**What `look` is worth,** from one trial on a draft for module 10. With the labels "(late)" and "(again)" swapped in the picture, it found the swap in every step where it happened, and quoted the lesson's line. On the correct version it made one claim, about a border that was too dark. That was false: the colour was the same as on the button beside it.

If Gemini doesn't answer, the writer goes on alone. Without a browser there is no check, and the gate holds the module.

## When a module is ready
`gate.py NN --ready` checks all of this:
- the lab's starter fails its tests, the solution passes them, also under the memory checkers
- both readers read the module: their trials count (see below)
- both students passed the lab without seeing the solution, and scored 10 or more of 12
- the blind student scored 6 or less, and at least one student solved the hidden task
- no open blocker or major finding, and every closed one has evidence from someone other than the writer
- if it has visuals: each stands in a lesson with its description, and `visuals.py check` passed for exactly these files
- its ordinary tests passed on the bench Pi (`bench.py test NN`, pretend hardware, no wires needed), or Mike waived that. A waiver counts only with his signature in the record
- every promise about the real Pi stands in the register `qa/wired/mNN.json`, none of them is known to fail, and a checker signed the bench verdict
- everything is committed; no keys, compiled files or stray files

## A reader's trial counts only if the module was read

In module 03 a reader left out lessons and the tutorial and handed in no lab, and the score said nothing about the module. So Mike decided on 30 December 2026, for every module:

| Verdict | When | Then |
|---|---|---|
| counts | the session log shows every lesson, the tutorial and the lab text to the end, and the lab was handed in | the score stands, good or bad. It is never repeated |
| void | something of that is missing, whatever the score | it stays on record. Once more with the same pack: `box.py pack NN luna`, a new card, `box.py grade NN luna`. Void again: the card is blocked for Mike |
| no verdict | the log is missing or cannot be read, or the trial is not finished | nothing is graded. Look at the card |

`trial.py` reads the log and names each file that was not opened, or only in part. `box.py grade` prints its verdict before it opens the quiz. It compares the lines of the files with what the tools answered, so it doesn't matter how the reader opened them. It can see what was on the reader's screen, not what was understood. The blind student has nothing to read, so the rule is not for it.

So that nobody fails at finding the files, `box.py` ends each reader's `STUDENT.md` with their full paths, one per line, in reading order. In round 4 of module 03 a reader stopped after two files because a command to list the folder was refused.

Records from before the rule stay valid for the modules that were already published. No list says which: git does, see `before_the_rule` in `evidence.py`.

## Software ready, hardware verified: two answers

| | Software ready | Hardware verified |
|---|---|---|
| Question | May this version go out? | May we say that it works on the real breadboard? |
| Checks waiting for wires | don't stop it, and are listed in the release | stop it |
| A check that failed on the hardware | stops it | stops it |
| Where | `gate.py NN --ready`, `"passed"` | `wired.py claim [NN]`, `"hardware_verified"`, and for the public the block in `STATUS.md` |

Mike decided this in December 2026: the bench is not wired yet, and that must not hold back updates. The wired review still has to happen. `wired.py list` is its work list. A check may wait only while `~/course-work/bench.json` says that something it needs is not wired. Once it is wired, the check is due and stops the module's next release until it is done.

## Every result belongs to a version

A test result says nothing about a text or a program that changed afterwards. So each record carries a fingerprint, and the gate compares it with the files as they are now. `evidence.py NN` shows what is current.

| Result | Belongs to | Out of date when |
|---|---|---|
| build gate, bench verdict, wired check | the module's lessons and code, shared build files, library up to this module. A wired check also: what its entry in the register asks | any of these change |
| tests on the bench Pi | the same without the lessons | the code changes |
| browser check of the visuals | the exact files in `content/mNN/visuals/` | one of them changes |
| quiz, student lab, new task | the pack the student got, its answer key and its hidden task | a lesson, the starter, the quiz, the task or an earlier module's `introduces` changes. A visual's caption and description are part of the lesson; the picture itself is not in the pack |

**So the order matters:** first finish the text and the visuals, then fill the rooms (`box.py pack`), then the students, then `box.py grade`. A correction after that means fresh students. The walkthrough and the solution are not in the pack: changing them costs only a new run on the bench Pi and a new verdict. A changed picture costs a new `visuals.py check` and a new verdict.

The gate never opens the hidden task. `box.py pack` notes size and times of its files outside the repository, and the gate compares those. If somebody touched the files, the students' results count as *stale* until the checker, who may read the task, runs `evidence.py attest NN`. It confirms that the task is still the one in the rooms, or asks for a new pack.

The gate's words: *failed* is a real failure. *Malformed* is a student's record that cannot be right: `"false"` as text, 13 of 12, a score for a quiz that was not handed in. A file of evidence that nobody can read is malformed too: a byte that is not UTF-8, or half a JSON file. The gate names the file and the reason. Don't repair a student's record by hand, run `box.py grade NN` again. Bring back any other file from its last good commit, or let whoever wrote it write it again. *Missing*, *stale* and *no verdict* mean that there is no usable answer: nobody ran it, it is about another version, or a tool, a connection or a student's model stopped half-way. They stop a release just the same, but there is nothing to repair in the module. One exception: if the memory checkers cannot start on the bench Pi and the run says so, that run is excused, because the studio gate makes it too. A run that left no result at all is *missing*. A failure stays until the same run passes. When a provider **flags** a card, that is neither: leave it for Mike. Don't repeat it, reword it or give it to another model.

## What a release does

`pipeline.py merge NN` looks for blockers before it changes anything (`pipeline.py preflight NN` does only this): origin is exactly Mike's repository, main is clean and equal to origin/main, the branch is committed and contains the current main, and the hardware block in `STATUS.md` is what the records say. Then it runs the ready gate, builds the merged version outside the repository, tests it and pushes that commit. What goes out is exactly the commit that the gate checked, students' and bench records included, plus the gate's own record. New commits on the branch during the release stop it. So does a git command that fails, and the push target is compared once more right before sending. The push itself doesn't use main's `origin`, which anybody can change: it starts from a temporary empty repository that knows only the approved address and your login. The script then asks GitHub whether the commit is there, and only then moves the local main. If a step fails before the push, main is as it was.

Background work cannot push. So the merge card goes as far as `pipeline.py merge NN --no-push`: all of the above except the push. Then it blocks with the command that publishes, and the lead runs that in the chat.

| The last message says | GitHub has the commit | What to do |
|---|---|---|
| `merged and pushed`, `pushed STATUS.md` | yes | nothing |
| `is ready to publish, and NOT published` | no | run the command it prints, from the chat |
| `NOT PUBLISHED` | no | remove the cause, then start again |
| `NOT CONFIRMED` | nobody knows | look at origin/main first. Trying again blindly is wrong |
| `PUBLISHED, but … NOT finished`, `is on origin/main …, but … NOT finished` | yes | only the local steps it names. Never push again |
| `PUBLISHED: STATUS.md is on origin/main` | yes | nothing |

Only the hardware block in `STATUS.md`, which a script writes from the records, is authoritative on whether the hardware was checked. No script judges the prose around it or in the other public texts: reviewers read that.

`qa/bench/baseline.json` is the record of the first run on the Pi. It stays where it is, uncommitted, and no release picks it up.

## The two Pis

| | Studio | Bench |
|---|---|---|
| Runs | Hermes, the board, writing, reviewing, students | The course's programs, nothing else |
| Hardware | 4 GB or more; USB SSD recommended | **Raspberry Pi 4B** with the breadboard |
| Holds keys and tokens | yes | never |
| May be rebooted, unplugged, reflashed | no | yes, that is its job |

More agents would not make this faster: the models do the thinking elsewhere, and their usage limits are the bottleneck. A clean second board does make it better.

## Files

| Path | What |
|---|---|
| `PROMPT.md` | What you paste into the lead once |
| `BACKLOG.json` | Modules in working order, with the known problem of each |
| `skills/`, `student-skills/` | Instructions per role. Students get only their own |
| `scripts/pipeline.py` | Creates the cards of a module, shows status, merges |
| `scripts/box.py` | Fills the sealed rooms and grades what the students did |
| `scripts/trial.py` | Did the reader read the module? Reads the session log in the reader's Hermes profile |
| `scripts/gate.py`, `findings.py` | The checks that need no model |
| `scripts/gemini.py` | The closed-off call to Gemini, shared by the next two |
| `scripts/visuals.py` | Plans, drafts, checks and looks at visuals |
| `../site/embed.py` | What a `visual` block means: its frame on the site, its words in the student pack |
| `scripts/second_reader.py` | Has Gemini read a module, and checks its quotes. `--check` tests the sign-in and the wall |
| `scripts/make_profiles.py` | Sets up the six roles: model, limits, skills |
| `scripts/evidence.py` | Which version a result belongs to |
| `scripts/wired.py` | The register of checks that need the wired bench. Also writes the hardware block in `STATUS.md`; `wired.py block --write` renews it, for example after a lesson changed or main was merged into the branch |
| `scripts/bench.py` | The complete list of what agents may do on the bench Pi |
| `../qa/test_release_gates.py`, `../qa/test_pipeline.py`, `../qa/test_visuals.py`, `scripts/test_box_pack.py`, `scripts/test_box_grade.py` | Tests of these scripts on an invented course, with invented session logs from `scripts/pretend_log.py`. Run all of them after every change. They never touch the live board: `hermes` is a stub there |
| `setup.sh`, `preflight.sh` | Prepare the studio, and check that it is ready |

Hermes may suggest changes to the skills. They wait for approval (`/skills pending`), because instructions that drift are hard to notice. Lasting changes belong in this folder.
