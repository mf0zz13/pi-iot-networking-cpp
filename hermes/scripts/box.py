#!/usr/bin/env python3
"""The student's sealed room.
  box.py exam-check NN   is the hidden task fair? (reference passes, starter fails)
  box.py pack NN         fill the rooms: blind (quiz + task, no lessons), luna and haiku (lessons, lab, quiz, task)
  box.py pack NN WHO     fill only the room of one reader (luna or haiku) again, from the same pack: after a void trial, once
  box.py grade NN [WHO]  first the verdict of trial.py on each reader, then run each student's own code against the real tests; writes qa/students/mNN-<who>.json
                         and the blind student's answers with the reasons to $COURSE_WORK/grading/mNN-blind-reasons.json.
                         That file is private: nothing from it goes on a card or into git, where a later student could see it
                         With WHO only that room; the records of the others stay as they are, byte for byte
Exit code 1: the task or the pack is not good, or a rerun is not allowed. Exit code 2: a checking tool is missing or broken, so there is no verdict,
the rooms cannot be opened to the student account, so they are not ready, or nobody can say whether a reader read the module.
exam-check and grade need g++ with ASan + UBSan. Where ASan cannot start (39-bit Raspberry Pi kernel) they need Valgrind and
matching libc6-dbg: installed, on PATH as in code/check.sh, or unpacked in $COURSE_TMP/vg (root/ and extra/)."""
import functools, grp, json, os, pathlib, re, shutil, stat, sys, tempfile
from common import BOX, EXAM, ROOT, STUDENTS, TMP, load, module_dir, run, save
sys.path.insert(0, str(ROOT / "qa"))
from common import WORK
WITHHELD = "withheld: the output of the hidden test is kept outside git"; NO_COMPILE = "does not compile: "

class ToolError(Exception):
    """The machine is at fault, not the answer."""
class ValgrindFailed(ToolError):
    """The message quotes the program that was running. If that was the hidden test, grade must show neither it nor the output."""
    def __init__(self, output): super().__init__("Valgrind failed; it needs libc6-dbg of the same version as libc6:\n" + output[-1500:]); self.output = output

# GCC's ASan allocator cannot reserve this address on a 39-bit kernel. No other startup failure permits the fallback (same rule as Course.cmake).
ASAN_39BIT = re.compile(r"AddressSanitizer: CHECK failed: sanitizer_allocator_primary64.h:[0-9]+ .*address_range.Init.*0x500000000000, 0xfffffffffffffff4")
# Built with the exam's own flags, headers and libraries. No argument: clean. One: use after free, which UBSan cannot see. Two: signed overflow.
SMOKE = """#include <nktest.hpp>
int main(int argc, char**) {
  volatile int* heap = new int[1]{};
  volatile int sum = 2147483646;
  delete[] heap;
  if (argc == 2) sum = heap[0];
  if (argc == 3) sum = sum + argc;
}
"""

def build(source, exe, sanitizers, *include):
    cmd = ["g++", "-std=c++20", "-O1", "-g", f"-fsanitize={sanitizers}", "-fno-sanitize-recover=undefined", "-Wall"]
    for i in (*include, ROOT / "code/netkit/include", ROOT / "code/testing"): cmd += ["-I", i]
    try: return run([*cmd, source, "-o", exe, "-pthread", "-lssl", "-lcrypto"], timeout=900, errors="replace")
    except OSError as e: raise ToolError(f"cannot run the compiler: {e}")

def execute(exe, valgrind, *args):
    """Run a test program: (passed, output). Under Valgrind every report counts, also one from a child process whose exit code the test ignores."""
    env = {**os.environ, "NK_SIM": "1"}; text = lambda t: t.decode(errors="replace") if isinstance(t, bytes) else t   # after a timeout it is bytes
    if not valgrind:
        r = run([exe, *args], timeout=120, env=env, errors="replace"); return r.returncode == 0, text(r.stdout) + r.stderr
    with tempfile.TemporaryDirectory(dir=TMP, prefix="exam-logs-") as logs:
        env["UBSAN_OPTIONS"] = ":".join(filter(None, (env.get("UBSAN_OPTIONS"), f"log_path={logs}/ubsan")))
        try: r = run([*valgrind, f"--log-file={logs}/memcheck.%p", exe, *args], timeout=600, env=env, errors="replace")
        except OSError as e: raise ToolError(f"cannot run Valgrind: {e}")
        log = {p.name: p.read_text(errors="replace") for p in sorted(pathlib.Path(logs).iterdir())}
    memcheck = [t for n, t in log.items() if n.startswith("memcheck.")]; out = "".join(log.values()) + text(r.stdout) + r.stderr
    if not memcheck or any(re.search(r"^(==\d+== )?valgrind: ", t, re.M) for t in memcheck):   # it did not start, or it broke down itself
        raise ValgrindFailed(out)
    return r.returncode == 0 and not any(log.values()), out

def find_valgrind():
    local = TMP / "vg"; exe = shutil.which("valgrind"); extra = []
    if not exe and (local / "root/usr/bin/valgrind").exists():
        exe = local / "root/usr/bin/valgrind"; extra = [f"--extra-debuginfo-path={local / 'extra'}"]
        os.environ["VALGRIND_LIB"] = str(local / "root/usr/libexec/valgrind")
    if not exe: raise ToolError(f"ASan cannot start on this kernel and there is no Valgrind: install valgrind and matching libc6-dbg, or unpack them in {local}")
    return [exe, "--tool=memcheck", "--leak-check=full", "--error-exitcode=99", "--exit-on-first-error=yes", "--quiet", "--trace-children=yes",
            "--trace-children-skip=/bin/*,/usr/bin/*,*/python3,*/python3.[0-9]*", *extra]

@functools.cache
def checkers():
    """(sanitizers, Valgrind command or []) for this machine, after proof that they pass a clean program and catch two planted errors."""
    with tempfile.TemporaryDirectory(dir=TMP, prefix="exam-smoke-") as d:
        src, exe = pathlib.Path(d, "smoke.cpp"), pathlib.Path(d, "smoke"); src.write_text(SMOKE)
        def smoke(sanitizers):
            r = build(src, exe, sanitizers)
            if r.returncode: raise ToolError(f"cannot build a small program with -fsanitize={sanitizers}:\n{r.stderr[-1500:]}")
        found = "address,undefined", []; smoke(found[0]); ok, out = execute(exe, [])
        if not ok and os.uname().sysname == "Linux" and os.uname().machine == "aarch64" and ASAN_39BIT.search(out):
            found = "undefined", find_valgrind(); smoke(found[0]); ok, out = execute(exe, found[1])
        if not ok: raise ToolError(f"a clean program fails under the memory checkers:\n{out[-1500:]}")
        for args, report in ((["freed"], "Invalid read|heap-use-after-free"), (["signed", "overflow"], "signed integer overflow")):
            ok, out = execute(exe, found[1], *args)
            if ok or not re.search(report, out): raise ToolError(f"the memory checkers miss a planted error ({report}):\n{out[-1500:]}")
    print("memory checkers:", "UBSan + Valgrind Memcheck (ASan cannot start on this kernel)" if found[1] else "ASan + UBSan", flush=True)
    return found

def compile_task(nn, answer, tag):
    """(passed, full output) for one answer. The output can quote the hidden test. Raises ToolError when this machine cannot give a verdict."""
    test, exe = EXAM / f"m{nn}/hidden_test.cpp", TMP / f"exam-{nn}-{tag}"; sanitizers, valgrind = checkers()
    if not test.exists(): raise ToolError(f"missing: {test}")
    r = build(test, exe, sanitizers, answer.parent)
    if r.returncode: return False, NO_COMPILE + r.stderr
    return execute(exe, valgrind)

def excerpt(out):
    """For the screen. A Memcheck report starts with what went wrong, a test run ends with it: keep both ends."""
    if out.startswith(NO_COMPILE): return NO_COMPILE + out[len(NO_COMPILE):][-600:]
    return out if len(out) <= 1200 else out[:600] + "\n...\n" + out[-600:]

def exam_check(nn):
    exam = EXAM / f"m{nn}"; need = ("task.md", "starter/answer.hpp", "reference/answer.hpp", "hidden_test.cpp")
    missing = [n for n in need if not (exam / n).exists()]
    if missing: sys.exit(f"missing in {exam}: {', '.join(missing)}")
    good, why = compile_task(nn, exam / "reference/answer.hpp", "reference"); easy, _ = compile_task(nn, exam / "starter/answer.hpp", "starter")
    if not good: sys.exit("the reference answer fails its own test: " + excerpt(why))
    if easy: sys.exit("the unchanged starter already passes: the test checks nothing")
    print(f"module {nn}: hidden task is fair")

def share(*paths):
    """Open exactly these files and folders to the student account (group coursebox, see setup.sh) and to nobody else.
    Inheriting the group is not enough: copytree gives a folder its source's mode, without setgid, and what is made in it later gets our own group."""
    p = "the rooms"
    try:
        gid = grp.getgrnam("coursebox").gr_gid
        for p in paths:
            fd = os.open(p, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK)   # a link must not open something outside the room
            try:
                old = os.fstat(fd).st_mode; mode = 0o2770 if stat.S_ISDIR(old) else 0o770 if old & 0o100 else 0o660
                os.fchown(fd, -1, gid); os.fchmod(fd, mode); new = os.fstat(fd)   # look again: fchmod drops setgid silently if we are not in the group
                if (new.st_gid, stat.S_IMODE(new.st_mode)) != (gid, mode): raise OSError(f"it still has group {new.st_gid} and mode {stat.filemode(new.st_mode)}")
            finally: os.close(fd)
    except (KeyError, OSError) as e: raise ToolError(f"cannot open {p} to the student account (group coursebox): {e}")

def make(nn, who):
    r = run([sys.executable, ROOT / "qa/make_pack.py", nn, TMP / f"pack-{nn}-{who}/pack"])
    if r.returncode: sys.exit(r.stderr)

def reading_list(room):
    """For the end of the reader's STUDENT.md: every file to read, in order, so that nobody has to list a folder first. In module 03 a reader stopped because that command was refused."""
    last = {"tutorial.md": 1, "lab.md": 2}; files = sorted((room / "read").iterdir(), key=lambda p: (last.get(p.name, 0), p.name))
    return "\n## The files to read, in this order\n\nThis list is complete, so you don't have to list the folder.\n\n" + "".join(f"{p}\n" for p in (room / "already_know.md", *files))

def fill(nn, who):
    dst = BOX / f"m{nn}" / who; exam = EXAM / f"m{nn}"; shutil.rmtree(dst, ignore_errors=True); dst.mkdir(parents=True)
    src = TMP / f"pack-{nn}-{STUDENTS[0] if who == 'blind' else who}/pack"
    if who == "blind": shutil.copy(src / "quiz_questions.json", dst)
    else: shutil.copytree(src, dst, dirs_exist_ok=True); (dst / "STUDENT.md").write_text((ROOT / "qa/STUDENT.md").read_text(encoding="utf-8") + reading_list(dst), encoding="utf-8")
    (dst / "task").mkdir(); shutil.copy(exam / "task.md", dst / "task"); shutil.copy(exam / "starter/answer.hpp", dst / "task")
    for part, to in (("netkit/include", "task/include"), ("testing", "task/testing")): shutil.copytree(src / "code" / part, dst / to)
    share(dst, *dst.rglob("*"))

def pack(nn):
    import evidence; exam_check(nn); evidence.unseal(nn); room = BOX / f"m{nn}"
    for who in STUDENTS: make(nn, who)
    room.mkdir(parents=True, exist_ok=True); share(room)
    for who in ("blind", *STUDENTS): fill(nn, who)
    print(f"module {nn}: rooms ready in {room}")
    evidence.seal(nn, room)   # from here on a result can say which version it belongs to

def one_more(nn, who, session=None):
    """Why this reader may not have another trial with this pack, or None. session: a trial that is over, which may be the one in the record."""
    import evidence; r, void = evidence.trials(nn, who); t = (r or {}).get("trial"); t = t if isinstance(t, dict) else {}
    if session and session == t.get("session"): return None                # the same trial, graded again
    if t.get("verdict") == evidence.COUNTS: return f"{who} has a trial with this pack that counts. It is never repeated, its score stands"
    if len(void) >= 2: return f"both trials of {who} with this pack are void: block the card for Mike"

def pack_one(nn, who):
    """The second trial of one reader. Same pack, same name of the pack, and nothing in the other rooms or in the records changes."""
    import evidence, trial; evidence.check_rooms(nn, but=who); t = trial.judge(nn, who); r, _ = evidence.trials(nn, who); known = (r or {}).get("trial")
    if t["state"] in ("running", "unreadable") and evidence.manifest(nn)["rooms"][who]: raise ToolError(f"room {who} stays as it is: {t['why']}")
    if why := one_more(nn, who): sys.exit(f"room {who} stays as it is: {why}")
    if t["state"] == "finished" and not (isinstance(known, dict) and known.get("session") == t["session"]):
        sys.exit(f"room {who} stays as it is: its trial is over and not on record yet. First: box.py grade {nn} {who}")
    make(nn, who); evidence.unseal_one(nn, who); fill(nn, who); evidence.seal_one(nn, who, BOX / f"m{nn}" / who)
    print(f"module {nn}: room {who} filled again from pack {evidence.manifest(nn)['pack_id'][:12]}; the other rooms and all records are as they were")

def lab(nn, folder):
    """Put the student's starter into a clean copy of the course and run the real tests."""
    src, work = module_dir(nn), TMP / f"verify-{nn}-{folder.name}"; shutil.rmtree(work, ignore_errors=True); work.mkdir(parents=True)
    for d in ("cmake", "testing", "tools", "netkit", src.name): shutil.copytree(ROOT / "code" / d, work / d, ignore=shutil.ignore_patterns("build"))
    shutil.copy(ROOT / "code/check.sh", work); mine = folder / "code" / src.name / "lab/starter"
    if not mine.exists(): return False
    shutil.rmtree(work / src.name / "lab/starter"); shutil.copytree(mine, work / src.name / "lab/starter")
    return run([work / "check.sh", nn], env={**os.environ, "BUILD_ROOT": str(TMP / f"build-{work.name}"), "NK_SIM": "1"}).returncode == 0

def keep_private(nn, who, output, what="the output of the hidden test", end=".txt"):
    """What the hidden test says about a failed answer can quote the test, and the record goes into git. So the full text goes to
    $COURSE_WORK/grading/mNN-<who>.txt, for this account only. The same if Valgrind breaks down: its stack traces name parts of the test.
    what and end: for another text that must stay private, and the end of its file's name.
    None: there is no output, so remove what an earlier grade left.
    If that fails, grade stops with exit code 2 before it writes this student's record. Returns the path."""
    folder = WORK / "grading"; path = folder / f"m{nn}-{who}{end}"
    try:
        if folder.is_symlink(): raise OSError(f"{folder} is a link")   # it could lead into a repository
        if output is not None: folder.mkdir(mode=0o700, exist_ok=True)
        if folder.is_dir(): folder.chmod(0o700); path.unlink(missing_ok=True)
        if output is not None:
            with open(os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600), "w", encoding="utf-8") as f: os.fchmod(f.fileno(), 0o600); f.write(output)
    except OSError as e: raise ToolError(f"cannot keep {what} for {who} private, so there is no new record: {e}")
    return path

def reasons(folder, pack_id):
    """What the blind student chose and why, as (text for the private file, number of answers with a reason). (None, 0) if no quiz was handed in.
    The student wrote these files: a link is not followed, and a file that is no JSON is kept as it is."""
    def handed(name):
        p = folder / name
        if p.is_symlink() or not p.is_file(): return None
        try: text = p.read_text(encoding="utf-8", errors="replace")
        except OSError as e: return f"cannot be read: {e.strerror}"
        try: return json.loads(text)
        except ValueError: return text
    chosen, report = handed("answers.json"), handed("student_report.json")
    if chosen is None: return None, 0
    given = report.get("answers") if isinstance(report, dict) else None; given = given if isinstance(given, dict) and isinstance(chosen, dict) else {}
    n = sum(isinstance(a, dict) and isinstance(a.get("reason"), str) and bool(a["reason"].strip()) for a in (given.get(q) for q in chosen)) if given else 0
    return json.dumps({"pack_id": pack_id, "chosen": chosen, "report": report}, indent=1) + "\n", n

def verdicts(nn, readers):
    """{reader: trial} for those that can be graded. Printed before anybody opens a quiz. The second value: did every reader get a verdict?"""
    import evidence, trial; found = {}
    for who in readers:
        t = trial.judge(nn, who); print(f"{nn} {who:6} trial {t['verdict']}: {trial.in_words(t)}", flush=True)
        if t["verdict"] == evidence.NO_VERDICT: continue
        if why := one_more(nn, who, t["session"]): print(f"{nn} {who:6} not graded: {why}", flush=True)
        else: found[who] = t
    return found, len(found) == len(readers)

def with_void(nn, who, out):
    """Void trials stay on record: the one that this record replaces moves into it, without the reader's report, which git has."""
    import evidence; old = evidence.record(nn, who); old = old if isinstance(old, dict) else {}; t = old.get("trial"); void = old.get("void_trials"); void = void if isinstance(void, list) else []
    if isinstance(t, dict) and t.get("verdict") == evidence.VOID and t.get("session") != out["trial"]["session"]: void = [*void, {k: v for k, v in old.items() if k not in ("report", "void_trials")}]
    if void: out["void_trials"] = void

def grade(nn, only=None):
    from grade import grade as quiz
    checkers(); gone = [t for t in ("bash", "cmake", "ctest", "make") if not shutil.which(t)]
    if gone: raise ToolError(f"the lab check needs {', '.join(gone)}")
    import evidence; evidence.check_rooms(nn)   # stops, without a verdict, if the rooms hold another version
    everyone = (only,) if only else ("blind", *STUDENTS); trials, all_clear = verdicts(nn, [w for w in everyone if w != "blind"])
    for who in everyone:
        if who != "blind" and who not in trials: continue
        folder = BOX / f"m{nn}" / who; out = {"student": who, "module": nn, **({"trial": trials[who]} if who in trials else {})}; ans = folder / "answers.json"
        try: out["quiz"] = quiz(nn, ans)
        except Exception as e: out["quiz"] = None; out["quiz_problem"] = str(e)
        broken = None
        try: ok, why = compile_task(nn, folder / "task/answer.hpp", who); out["transfer_passed"] = ok
        except ValgrindFailed as e: broken = e.output
        if broken is not None:   # not inside except: if something else went wrong there, Python would print the first exception too, with the output
            raise ToolError(f"Valgrind failed on the answer of {who}; it needs libc6-dbg of the same version as libc6. Its output can quote the hidden test, so it is only in {keep_private(nn, who, broken)}")
        if not ok: out["transfer_output"] = WITHHELD
        if who != "blind": out["lab_verified"] = lab(nn, folder); out["report"] = load(folder / "student_report.json")
        evidence.stamp(nn, who, out); keep_private(nn, who, why if "transfer_output" in out else None)   # stamp drops the field if no task was handed in
        why, n = reasons(folder, out["evidence"]["pack_id"]) if who == "blind" else (None, 0)
        if who == "blind": keep_private(nn, who, why, "the reasons", "-reasons.json")
        if who in trials: with_void(nn, who, out)
        save(ROOT / f"qa/students/m{nn}-{who}.json", out); word = lambda v: "not handed in" if v is None else "passed" if v else "failed"
        print(f"{nn} {who:6} quiz {(out['quiz'] or {}).get('score', 'none')}/12  new task {word(out['transfer_passed'])}" + (f"  lab {word(out['lab_verified'])}" if who != "blind" else f"  reasons {n}/12" if why else ""))
        if (trials.get(who) or {}).get("verdict") == evidence.VOID: print(f"{nn} {who:6} the trial is void, this score says nothing. " + (one_more(nn, who) or f"Once more, with the same pack: box.py pack {nn} {who}, then a new card for {who}"))
    if not all_clear: raise ToolError("not every reader has a verdict on the trial, so not every reader was graded: see above")

def main(args):
    cmd, *a = args or [""]; jobs = {("exam-check", 1): exam_check, ("pack", 1): pack, ("grade", 1): grade, ("pack", 2): pack_one, ("grade", 2): grade}
    if (cmd, len(a)) not in jobs or a[1:] and a[1] not in (STUDENTS if cmd == "pack" else ("blind", *STUDENTS)): sys.exit(__doc__)
    try: jobs[cmd, len(a)](*a)
    except ToolError as e: print(f"infrastructure error, no verdict: {e}", file=sys.stderr); sys.exit(2)

if __name__ == "__main__": main(sys.argv[1:])
