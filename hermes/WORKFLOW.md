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
| Everything ran on a PC | Hardware claims were predictions | The ordinary tests run on the real Pi before every merge. What needs wires waits in a register and is not claimed |
| Ten agents at once | Usage limits stopped all of them half-way, three times | Two at a time; the board waits and resumes by itself |
| Commits while others were writing | Half-finished edits and compiled files landed on main | One worktree per module, a commit hook, merge only through the gate |
| "Tests pass" was a sentence in a report | The first grader reported a pass without running a test | `gate.py` writes a record, and the merge reruns it |

## When a module is ready
`gate.py NN --ready` checks all of this:
- the lab's starter fails its tests, the solution passes them, also under the memory checkers
- both students passed the lab without seeing the solution, and scored 10 or more of 12
- the blind student scored 6 or less, and at least one student solved the hidden task
- no open blocker or major finding, and every closed one has evidence from someone other than the writer
- its ordinary tests passed on the bench Pi (`bench.py test NN`, pretend hardware, no wires needed), or Mike waived that. A waiver counts only with his signature in the record
- every promise about the real Pi stands in the register `qa/wired/mNN.json`, none of them is known to fail, and a checker signed the bench verdict
- everything is committed; no keys, compiled files or stray files

## Software ready, hardware verified: two answers

| | Software ready | Hardware verified |
|---|---|---|
| Question | May this version go out? | May we say that it works on the real breadboard? |
| Checks waiting for wires | don't stop it, and are listed in the release | stop it |
| A check that failed on the hardware | stops it | stops it |
| Where | `gate.py NN --ready`, `"passed"` | `wired.py claim [NN]`, `"hardware_verified"` |

Mike decided this in December 2026: the bench is not wired yet, and that must not hold back updates. The wired review still has to happen. `wired.py list` is its work list. A check may wait only while `~/course-work/bench.json` says that something it needs is not wired. Once it is wired, the check is due and stops the module's next release until it is done.

## Every result belongs to a version

A test result says nothing about a text or a program that changed afterwards. So each record carries a fingerprint, and the gate compares it with the files as they are now. `evidence.py NN` shows what is current.

| Result | Belongs to | Out of date when |
|---|---|---|
| build gate, bench verdict, wired check | the module's lessons and code, shared build files, library up to this module. A wired check also: what its entry in the register asks | any of these change |
| tests on the bench Pi | the same without the lessons | the code changes |
| quiz, student lab, new task | the pack the student got, its answer key and its hidden task | a lesson, the starter, the quiz, the task or an earlier module's `introduces` changes |

**So the order matters:** first finish the text, then fill the rooms (`box.py pack`), then the students, then `box.py grade`. A correction after that means fresh students. The walkthrough and the solution are not in the pack: changing them costs only a new run on the bench Pi and a new verdict.

The gate never opens the hidden task. `box.py pack` notes size and times of its files outside the repository, and the gate compares those. If somebody touched the files, the students' results count as *stale* until the checker, who may read the task, runs `evidence.py attest NN`. It confirms that the task is still the one in the rooms, or asks for a new pack.

The gate's words: *failed* is a real failure. *Malformed* is a student's record that cannot be right: `"false"` as text, 13 of 12, a score for a quiz that was not handed in. A file of evidence that nobody can read is malformed too: a byte that is not UTF-8, or half a JSON file. The gate names the file and the reason. Don't repair a student's record by hand, run `box.py grade NN` again. Bring back any other file from its last good commit, or let whoever wrote it write it again. *Missing*, *stale* and *no verdict* mean that there is no usable answer: nobody ran it, it is about another version, or a tool, a connection or a student's model stopped half-way. They stop a release just the same, but there is nothing to repair in the module. One exception: if the memory checkers cannot start on the bench Pi and the run says so, that run is excused, because the studio gate makes it too. A run that left no result at all is *missing*. A failure stays until the same run passes. When a provider **flags** a card, that is neither: leave it for Mike. Don't repeat it, reword it or give it to another model.

## What a release does

`pipeline.py merge NN` looks for blockers before it changes anything (`pipeline.py preflight NN` does only this): origin is exactly Mike's repository, main is clean and equal to origin/main, the branch is committed and contains the current main. Then it runs the ready gate, builds the merged version outside the repository, tests it and pushes that commit. What goes out is exactly the commit that the gate checked, students' and bench records included, plus the gate's own record. New commits on the branch during the release stop it. So does a git command that fails, and the push target is compared once more right before sending. The push itself doesn't use main's `origin`, which anybody can change: it starts from a temporary empty repository that knows only the approved address and your login. The script then asks GitHub whether the commit is there, and only then moves the local main. If a step fails before the push, main is as it was.

| The last message says | GitHub has the commit | What to do |
|---|---|---|
| `merged and pushed`, `pushed STATUS.md` | yes | nothing |
| `NOT PUBLISHED` | no | remove the cause, then start again |
| `NOT CONFIRMED` | nobody knows | look at origin/main first. Trying again blindly is wrong |
| `PUBLISHED, but … NOT finished`, `is on origin/main …, but … NOT finished` | yes | only the local steps it names. Never push again |
| `PUBLISHED: STATUS.md is on origin/main` | yes | nothing |

`merge` and `docs` also look for sentences in the public texts that say the hardware was checked. Bold, italics, code marks, links and line ends inside a paragraph make no difference. A "not", a plan or a count excuses a sentence only if the script knows every word between it and the claim: "Nobody reported any missing pages and the course is hardware-verified" is refused, "not all hardware checks passed" goes out. Adverbs may stand there ("not currently", "not independently tested"), except the ones that turn it round ("not only", "not merely"). The "not" ends with its own verb: "we did not tally and subsequently tested every lab on the wired bench" and "what we did not do was tested on the wired bench" are refused. So an honest sentence with unusual words can be refused too. The message quotes it: make it shorter, or put a full stop before the part about the hardware. "The labs are not hardware-verified" always works. The claims themselves are a list of wordings, and a new wording can get past it. Whether the hardware was checked stands in the records, and `wired.py claim` reads them. "3 of 12 wired checks passed" is always allowed.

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
| `scripts/gate.py`, `findings.py` | The checks that need no model |
| `scripts/evidence.py` | Which version a result belongs to |
| `scripts/wired.py` | The register of checks that need the wired bench |
| `scripts/wording.py` | Finds sentences in the public texts that say the hardware was checked |
| `scripts/bench.py` | The complete list of what agents may do on the bench Pi |
| `../qa/test_release_gates.py` | Tests of these scripts on an invented course. Run it after every change to them |
| `setup.sh`, `preflight.sh` | Prepare the studio, and check that it is ready |

Hermes may suggest changes to the skills. They wait for approval (`/skills pending`), because instructions that drift are hard to notice. Lasting changes belong in this folder.
