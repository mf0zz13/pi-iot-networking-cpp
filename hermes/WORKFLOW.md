# How the course gets made

## The idea in one paragraph
A module travels through a chain of cards on the Hermes kanban board. No model checks its own work, the reviewer comes from another company than the writer, students work in a room without the answers, and the last word belongs to scripts and to a real Raspberry Pi.

## The chain

```text
 write ─► hidden task ─┬─► blind student ──┐
 (only if unfinished)  ├─► student Luna ───┼─► review ─► fix ◄─► verify ─► bench Pi ─► merge
                       └─► student Haiku ──┘   finds     fixes    closes    real       gate
                                               only               or sends  hardware   + push
                                                                  back
```

| Step | Role | Model | Why this one |
|---|---|---|---|
| Write, fix | `course-writer` | Claude Opus 5.6, high | Leads the independent coding tests we found, and wrote modules 01-22, so the voice stays the same |
| Review, continuity | `course-reviewer` | GPT-6.3 Astra, high | Strongest model from the other vendor: it doesn't share the writer's blind spots |
| Hidden task, verify, bench | `course-checker` | GPT-6.2 Sol, high | Careful tool work at a quarter of Astra's price |
| Student, blind student | `course-luna` | GPT-6 Luna, low | Small and cheap: gets stuck where text is unclear |
| Second student | `course-haiku` | Claude Haiku 5.5, low | Same job, other vendor: different gaps in its knowledge |
| Coordinate | `course-lead` | GPT-6.2 Sol, medium | Mostly runs scripts and talks to Mike |
| Hard cases, by hand | any card | Claude Fable 5.2 | Costs twice Opus. Only when a card failed twice |

To change a model, edit the table in `scripts/make_profiles.py` and run `. ~/course-work/settings.sh && python3 hermes/scripts/make_profiles.py`.

**These choices are a starting point.** Benchmarks measure coding, not teaching. After five modules, compare: how many findings per module were real, how many fixes came back, how students did on the hidden task. Change what the numbers don't support.

## What changed from the first round, and why

| First round | What went wrong | Now |
|---|---|---|
| Reviewer edited the text directly | Nobody checked the reviewer's own changes | Reviewer writes findings with evidence, writer fixes, a third role closes them |
| Writer and reviewer were the same model | Shared blind spots | Two vendors |
| Quiz score showed "learning" | The student knew 10 to 12 of 12 answers before reading | Same model with and without the lessons, plus a hidden task it has not seen |
| Students were told not to look around | Several listed the project folder anyway | Own Linux account that cannot read it |
| Everything ran on a PC | Hardware claims were predictions | A bench step on the real Pi before every merge |
| Ten agents at once | Usage limits stopped all of them half-way, three times | Two at a time; the board waits and resumes by itself |
| Commits while others were writing | Half-finished edits and compiled files landed on main | One worktree per module, a commit hook, merge only through the gate |
| "Tests pass" was a sentence in a report | The first grader reported a pass without running a test | `gate.py` writes a record, and the merge reruns it |

## When a module is ready
`gate.py NN --ready` checks all of this:
- the lab's starter fails its tests, the solution passes them, also under the memory checkers
- both students passed the lab without seeing the solution, and scored 10 or more of 12
- the blind student scored 6 or less, and at least one student solved the hidden task
- no open blocker or major finding, and every closed one has evidence from someone other than the writer
- it ran on the bench Pi, or Mike waived that
- no keys, compiled files or stray files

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
| `scripts/gate.py`, `findings.py` | The checks that need no model |
| `scripts/bench.py` | The complete list of what agents may do on the bench Pi |
| `setup.sh`, `preflight.sh` | Prepare the studio, and check that it is ready |

Hermes may suggest changes to the skills. They wait for approval (`/skills pending`), because instructions that drift are hard to notice. Lasting changes belong in this folder.
