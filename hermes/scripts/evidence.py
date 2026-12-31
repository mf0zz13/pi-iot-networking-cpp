#!/usr/bin/env python3
"""Which version of a module does a result belong to?
  evidence.py NN            what is current and what is out of date
  evidence.py attest NN     only for whoever may read the hidden task: confirm that it is still the one in the rooms

A result is worth something only for the text and code it was made from. So every record carries fingerprints:
  source    the module's lessons and code, the shared build files and the library up to this module (git's own file hashes)
  code      the same without the lessons: what a build or a test on the Pi depends on
  pack      what a student gets, as qa/make_pack.py makes it from the current files, plus the quiz answers it is graded with
  pack_id   one filled set of rooms: the pack and the hidden task together. A random name, so it says nothing about the task
The rooms' own list of files stays in $COURSE_WORK/packs, outside git and out of the students' reach. The hidden task is attested there too:
pack and attest read it and note size, inode and times of its files. The gate compares only these, so it never opens the task. If they differ,
the gate cannot know whether the task changed and refuses the results until attest or pack has looked."""
import datetime, functools, hashlib, json, pathlib, re, sys, tempfile, uuid
from common import BOX, EXAM, ROOT, STUDENTS, TMP, WORK, load, module_dir, run, save
ROOMS = ("blind", *STUDENTS)
VERDICTS = COUNTS, VOID, NO_VERDICT = "counts", "void", "no verdict"   # on the trial of a reader, from trial.py

def now(to="seconds"): return datetime.datetime.now().astimezone().isoformat(timespec=to)
# The checking tool could not start: installed wrongly or not at all. That says nothing about the course's code.
# CMake's message() breaks lines where it likes, so \s+ stands wherever it may do that. The second text is an echo in check.sh and stays on one line.
# The third is the failed check in quotes, then the address: only that address, not one somewhere later in the output.
TOOL = re.compile(r'install\s+valgrind\s+and\s+matching\s+libc6-dbg|no memory checker selected|sanitizer_allocator_primary64\.h:\d+\s+"[^"]*"\s+\(0x500000000000,')
def outcome(r):
    """(state, why) of a finished command: passed, failed, or no verdict when the machine or the connection is at fault."""
    if r.returncode == 0: return "passed", ""
    if r.returncode == 124: return "no verdict", r.stderr.strip()[-200:]
    if TOOL.search(r.stdout + r.stderr): return "no verdict", "a memory checker is missing or cannot start"
    return "failed", (r.stdout + r.stderr)[-2500:]
def sha(data): return hashlib.sha256(data).hexdigest()
def digest(entries): return "sha256:" + sha("\n".join(sorted(entries)).encode())

def git(*args, root=ROOT, **kw):
    r = run(["git", "-C", root, *args], **kw)
    if r.returncode: sys.exit(f"git {' '.join(map(str, args))} failed in {root}: {r.stderr.strip()}")
    return r.stdout

def fingerprint(nn, part="source", rev=None, root=ROOT):
    """Of the files as they are now (also uncommitted ones), or of a commit. Equal content gives an equal result."""
    contract = git("show", f"{rev}:CONTRACT.md", root=root) if rev else (root / "CONTRACT.md").read_text()
    later = {f"code/netkit/include/{h}" for m, h in re.findall(r"^M(\d\d) (nk/\S+\.hpp)", contract, re.M) if m > nn}   # this module cannot include them
    paths = [f"code/{module_dir(nn).name}", "code/cmake", "code/testing", "code/tools", "code/check.sh", "code/netkit/include", *([f"content/m{nn}"] if part == "source" else [])]
    if rev: found = [(m, h, p) for m, _, h, p in (re.split(r"[ \t]", l, maxsplit=3) for l in git("ls-tree", "-r", "-z", rev, "--", *paths, root=root).split("\0") if l)]
    else:
        files = [p for p in dict.fromkeys(git("ls-files", "-co", "--exclude-standard", "-z", "--", *paths, root=root).split("\0")) if p and (root / p).is_file()]
        hashes = run(["git", "-C", root, "hash-object", "--no-filters", "--stdin-paths"], input="".join(f"{p}\n" for p in files)).stdout.split()
        if len(hashes) != len(files): sys.exit("git hash-object did not answer for every file")
        found = [("100755" if (root / p).stat().st_mode & 0o100 else "100644", h, p) for h, p in zip(hashes, files)]
    if not found: sys.exit(f"module {nn} has no files in {rev or root}")
    return digest(f"{m} {h} {p}" for m, h, p in found if p not in later)

def tree(folder):
    """{file: hash} for a folder outside git, without what a student's build leaves in build-lab."""
    return {str(p.relative_to(folder)): ("x" if p.stat().st_mode & 0o100 else "-") + sha(p.read_bytes()) for p in sorted(folder.rglob("*")) if p.is_file() and not {"__pycache__", "build-lab"} & set(p.relative_to(folder).parts)}

@functools.cache
def lesson_pack(nn):
    """Make the pack again from the current files and take its fingerprint. Needs no compiler and no hidden task."""
    with tempfile.TemporaryDirectory(dir=TMP, prefix=f"fingerprint-{nn}-") as d:
        r = run([sys.executable, ROOT / "qa/make_pack.py", nn, f"{d}/pack"])
        if r.returncode: sys.exit(f"cannot make the pack of module {nn}: {r.stderr[-800:]}")
        files = tree(pathlib.Path(d) / "pack")
    return digest([*(f"{h} {p}" for p, h in files.items()), *(f"{sha((ROOT / p).read_bytes())} {p}" for p in ("qa/STUDENT.md", f"content/m{nn}/quiz.json"))])

TASK = ("task.md", "starter/answer.hpp", "reference/answer.hpp", "hidden_test.cpp")
def exam_print(nn): return digest(f"{h} {p}" for p, h in tree(EXAM / f"m{nn}").items() if p in TASK)
def exam_state(nn):
    """{file: size, inode, times} without opening a file, or None if one is missing. The change time moves with every write, also when the other values are put back."""
    try: return {p: [s.st_size, s.st_ino, s.st_mtime_ns, s.st_ctime_ns] for p in TASK for s in [(EXAM / f"m{nn}" / p).stat()]}
    except OSError: return None
def look_at_exam(nn):
    """(digest, state) of the hidden task. Opens it: only for pack and attest."""
    before = exam_state(nn); seen = exam_print(nn)
    if before is None or exam_state(nn) != before: no_verdict(f"the hidden task of module {nn} is incomplete, or changed while it was read")
    return seen, before
def manifest_file(nn): return WORK / f"packs/m{nn}.json"
def manifest(nn): return load(manifest_file(nn)) or {}
def filled(m, who): return m.get("filled", {}).get(who) or m["packed"]   # when this room was filled: later than the others after a rerun

# --- used by box.py

def unseal(nn):
    """The rooms are about to be emptied. The old name stays: results that were already graded still belong to it."""
    m = manifest(nn)
    if m: save(manifest_file(nn), {**m, "rooms": None})

def seal(nn, room):
    old, pack, (exam, state) = manifest(nn), lesson_pack(nn), look_at_exam(nn); same = (old.get("pack"), old.get("exam")) == (pack, exam)
    save(manifest_file(nn), {"module": nn, "pack_id": old["pack_id"] if same else uuid.uuid4().hex, "pack": pack, "exam": exam, "exam_state": state, "revision": git("rev-parse", "HEAD").strip(),
                             "source": fingerprint(nn), "packed": now(), "filled": {w: now("microseconds") for w in ROOMS}, "rooms": {w: tree(room / w) for w in ROOMS}})
    print(f"module {nn}: pack {manifest(nn)['pack_id'][:12]} sealed")

def unseal_one(nn, who): m = manifest(nn); save(manifest_file(nn), {**m, "rooms": {**m["rooms"], who: None}})
def seal_one(nn, who, folder):
    """One room was filled again from the same pack. Everything else in the list stays, the name of the pack too."""
    m = manifest(nn); save(manifest_file(nn), {**m, "filled": {**{w: filled(m, w) for w in ROOMS}, who: now("microseconds")}, "rooms": {**m["rooms"], who: tree(folder)}})

def attest(nn):
    """The checker's statement after the task's files were touched. It says yes or no, and nothing about the task."""
    m = manifest(nn)
    if not m.get("exam"): no_verdict(f"module {nn} has no sealed pack: run box.py pack {nn}")
    exam, state = look_at_exam(nn)
    if exam != m["exam"]: no_verdict(f"the hidden task of module {nn} is not the one in the rooms: pack again and let the students work again")
    save(manifest_file(nn), {**m, "exam_state": state}); print(f"module {nn}: hidden task unchanged since pack {m['pack_id'][:12]}")

def no_verdict(why): print(f"no verdict: {why}", file=sys.stderr); sys.exit(2)

@functools.cache
def check_rooms(nn, but=None):
    """Before grading: do the rooms hold the current version, and are the questions still the ones we put there? but: a room that is about to be filled again."""
    m = manifest(nn)
    if not m.get("rooms"): no_verdict(f"nobody knows which version is in the rooms of module {nn}: run box.py pack {nn}, then let the students work again")
    if m["pack"] != lesson_pack(nn): no_verdict(f"module {nn} changed since its rooms were filled: pack again and let the students work again")
    if m["exam"] != exam_print(nn): no_verdict(f"the hidden task of module {nn} changed since its rooms were filled: pack again")
    for who, files in m["rooms"].items():
        if who == but: continue
        if not files: no_verdict(f"room {who} was not filled to the end: run box.py pack {nn} {who}")
        here = tree(BOX / f"m{nn}" / who); fixed = [p for p in files if p in ("quiz_questions.json", "task/task.md", "STUDENT.md") or p.startswith("read/")]
        changed = [p for p in fixed if here.get(p, "")[1:] != files[p][1:]]
        if changed: no_verdict(f"room {who}: {', '.join(changed[:4])} is not what box.py put there")

def handed_in(nn, who):
    """Which parts the student handed in: what is new or different in the room since it was filled."""
    first = manifest(nn)["rooms"][who]; here = tree(BOX / f"m{nn}" / who); lab = f"code/{module_dir(nn).name}/lab/starter/"
    part = lambda files: {p: h[1:] for p, h in files.items() if p.startswith(lab)}
    task = here.get("task/answer.hpp", "")[1:] != first["task/answer.hpp"][1:]
    return [n for n, yes in (("quiz", "answers.json" in here), ("task", task), ("lab", part(here) != part(first))) if yes]

def stamp(nn, who, out):
    """Add to one student's record what it belongs to, and whether the student handed in anything at all."""
    m = manifest(nn); handed = handed_in(nn, who)
    out["evidence"] = {"pack_id": m["pack_id"], "pack": m["pack"], "source": m["source"], "revision": m["revision"], "graded": now(), "handed_in": handed}
    if "quiz" not in handed: out["quiz"] = None                           # None: there is no result. That is not a wrong answer
    if "task" not in handed: out["transfer_passed"] = None; out.pop("transfer_output", None)
    if who != "blind" and "lab" not in handed: out["lab_verified"] = None

def trials(nn, who):
    """(record, void) of the trials of this reader with the pack that is in the rooms. record: the newest graded one, or None. void: every void one, that one included."""
    try: r = record(nn, who)
    except OSError: r = None
    mine = lambda t: isinstance(t, dict) and isinstance(t.get("evidence"), dict) and t["evidence"].get("pack_id") == manifest(nn).get("pack_id")
    verdict = lambda t: t["trial"].get("verdict") if isinstance(t.get("trial"), dict) else None
    if not isinstance(r, dict): return None, []
    old = r.get("void_trials"); old = old if isinstance(old, list) else []
    return r if mine(r) else None, [t for t in [*old, r] if mine(t) and verdict(t) == VOID]

# --- used by gate.py

PARTS = {"quiz": "quiz", "transfer_passed": "task", "lab_verified": "lab"}   # field of a record: what the student has to hand in for it
def unusable(name):
    """Which file of evidence cannot be used and why, or None. A file that is not there is no problem here: the check that needs it says so."""
    try: data = load(ROOT / name)
    except UnicodeDecodeError as e: return f"{name} is not UTF-8 text: byte 0x{e.object[e.start]:02x} at position {e.start}"
    except ValueError as e: return f"{name} is not JSON: {e}"
    except OSError as e: return f"{name} cannot be read: {e.strerror}"
    return None if data is None or isinstance(data, dict) else f"{name} holds {json.dumps(data)[:60]}, not a set of fields"
def record(nn, who):
    """What the student's file holds, or None without a file. For a file that cannot be used, the reason comes back as text, and problem() refuses it."""
    name = f"qa/students/m{nn}-{who}.json"; return unusable(name) or load(ROOT / name)

def answer(record, field):
    """(state, value, why) of one result in a record that problem() let through. State ok: the value can be used, and may still be a failure.
    Types are compared exactly, because Python counts the text "false" as true and True as the number 1."""
    part = PARTS[field]; value = record.get(field); handed = part in record["evidence"]["handed_in"]; bad = lambda why: ("malformed", None, why)
    if field not in record: return "missing", None, f"the record has no field '{field}'"
    if value is None and handed: return "no verdict", None, f"the {part} was handed in, but has no result{': ' + str(record['quiz_problem'])[:200] if part == 'quiz' and record.get('quiz_problem') else ''}"
    if value is None: return "no verdict", None, "nothing was handed in: a stopped model or an unfinished card, not a wrong answer. pipeline.py status shows which"
    if not handed: return bad(f"there is a result for the {part}, but the record says that it was not handed in")
    if field != "quiz": return ("ok", value, "") if type(value) is bool else bad(f"'{field}' is {json.dumps(value)[:60]}, not true or false")
    if not isinstance(value, dict): return bad(f"'quiz' is {json.dumps(value)[:60]}, not a graded quiz")
    score, of = value.get("score"), value.get("of")
    if type(score) is not int or type(of) is not int or of != 12 or not 0 <= score <= of: return bad(f"the quiz score is {json.dumps(score)[:30]} of {json.dumps(of)[:30]}, not a whole number from 0 to 12 of 12")
    return "ok", score, ""

def misshapen(e):
    """Why the part 'evidence' of a record cannot be read, or None."""
    if not isinstance(e, dict): return "'evidence' is not a set of fields"
    wrong = [k for k in ("pack_id", "pack", "revision") if k in e and not isinstance(e[k], str)]; handed = e.get("handed_in"); known = [*PARTS.values()]
    if wrong: return f"{', '.join(wrong)} in 'evidence' must be text"
    if not isinstance(handed, list) or any(h not in known for h in handed) or len(handed) != len(set(handed)): return f"'handed_in' must be a list that names each of {', '.join(known)} at most once"

TRIAL = "hermes/scripts/trial.py"
def before_the_rule(nn, who):
    """Is this the record of a module that was published before a reader had to have read it? Git answers, and there is no list that could grow: the first
    step of main that brought trial.py brought the rule, and the state of main before it is the last one without (as long as main has no trial.py: main as it is).
    The record must stand there byte for byte, beside a ready gate that passed. A new trial makes a new record, and that needs a verdict like all others."""
    added = git("log", "--first-parent", "--diff-merges=first-parent", "--no-patch", "--diff-filter=A", "--format=%H", "main", "--", TRIAL).split(); before = f"{added[-1]}^" if added else "main"; name = f"qa/students/m{nn}-{who}.json"
    def then(f): r = run(["git", "-C", ROOT, "show", f"{before}:{f}"], text=False); return r.stdout if r.returncode == 0 else None
    if then(name) is None or then(name) != (ROOT / name).read_bytes(): return False
    try: gate = json.loads(then(f"qa/gates/m{nn}.json") or b"{}")
    except ValueError: return False
    return isinstance(gate, dict) and gate.get("gate") == "ready" and gate.get("passed") is True

def not_counted(nn, who, record):
    """(state, why) if the trial of this reader does not count, else None. Only the word "counts" lets a result through."""
    if "trial" not in record: return None if before_the_rule(nn, who) else ("missing", f"the record doesn't say whether {who} read the module: box.py grade {nn} {who}")
    t = record["trial"]; verdict = t.get("verdict") if isinstance(t, dict) else None
    if verdict not in VERDICTS: return "malformed", f"'trial' must have a verdict, one of {', '.join(VERDICTS)}"
    if verdict == COUNTS and (t.get("not_opened") or t.get("opened_in_part") or t.get("lab_handed_in") is not True or "lab" not in record["evidence"]["handed_in"]):
        return "malformed", "the trial is said to count, but the same record names something that was not read or not handed in"
    if verdict == VOID: return "no verdict", f"the trial is void, whatever its score: {who} did not read everything or handed in no lab. See 'trial' in the record, then box.py pack {nn} {who}"
    if verdict == NO_VERDICT: return "no verdict", f"nobody knows whether {who} read the module"

def problem(nn, who, record):
    """None if this is the record of this student in this module, for the current version; otherwise (state, why)."""
    if record is None or record == {}: return "missing", "no result"
    if not isinstance(record, dict): return "malformed", f"{str(record)[:200]}. Don't repair it by hand: box.py grade {nn} writes it again"
    if (record.get("student"), record.get("module")) != (who, nn): return "missing", f"no result of {who} in module {nn}: the file holds the record of {record.get('student')} in module {record.get('module')}"
    e = record.get("evidence") or {}; m = manifest(nn)
    if e and (why := misshapen(e)): return "malformed", why
    if not e.get("pack_id") or not e.get("pack"): return "missing", "the result does not say which pack it belongs to: grade a fresh pack with box.py"
    if e["pack"] != lesson_pack(nn): return "stale", f"made from {e.get('revision', '?')[:10]}; what students get has changed since. Pack again and let them work again"
    if not m: return "missing", f"{manifest_file(nn)} is gone, so the pack cannot be confirmed"
    if e["pack_id"] != m.get("pack_id"): return "stale", "the hidden task or the pack was replaced after this result"
    if not m.get("exam_state") or m["exam_state"] != exam_state(nn): return "stale", f"the hidden task may have changed since the rooms were filled. A checker looks: evidence.py attest {nn}"
    if who in STUDENTS: return not_counted(nn, who, record)

if __name__ == "__main__":
    if not re.fullmatch(r"(attest )?\d\d", " ".join(sys.argv[1:])): sys.exit(__doc__)
    nn = sys.argv[-1]
    if len(sys.argv) == 3: attest(nn); sys.exit()
    print(f"module {nn} at {git('rev-parse', '--short', 'HEAD').strip()}\nsource {fingerprint(nn)}\ncode   {fingerprint(nn, 'code')}\npack   {lesson_pack(nn)}")
    for who in ROOMS: p = problem(nn, who, record(nn, who)); print(f"{who:6} {p[0] + ': ' + p[1] if p else 'current'}")
