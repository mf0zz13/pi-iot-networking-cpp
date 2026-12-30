#!/usr/bin/env python3
"""Do the release scripts hold back what they must, and let through what they may?
  python3 qa/test_release_gates.py            all tests, about five minutes on the studio Pi
  python3 qa/test_release_gates.py Wired      one class; add -f to stop at the first failure
  SCRIPTS=/path/to/hermes/scripts python3 qa/test_release_gates.py      test another version of the scripts

Every test makes an invented course with its own origin (a folder), rooms, hidden task and bench, and runs the real scripts in it.
Nothing here touches the real course, GitHub, the rooms, a hidden task or the bench Pi. ssh and rsync are replaced by programs that
stay on this machine, and no C++ is compiled: the invented check.sh and compiler only look for the word `works` in a file."""
import importlib.util, json, os, pathlib, re, shutil, subprocess, sys, tempfile, unittest
REPO = pathlib.Path(__file__).resolve().parent.parent
SCRIPTS = pathlib.Path(os.environ.get("SCRIPTS", REPO / "hermes/scripts")).resolve()
sys.path.insert(0, str(REPO / "hermes/scripts")); import pretend_log
TMP = pathlib.Path(os.environ.get("COURSE_TMP", pathlib.Path.home() / "course-work/tmp")); NN = "90"; CODE = f"code/m{NN}-demo"
APPROVED = "https://github.com/mf0zz13/pi-iot-networking-cpp.git"; BASELINE = "qa/bench/baseline.json"

KINDS = ("concept", "applied", "course")
QUIZ = [{"id": i + 1, "kind": KINDS[i % 3], "q": f"question {i}", "options": ["a", "b", "c", "d"], "answer": i % 4, "explain": "because"} for i in range(12)]
META = {"number": NN, "slug": "demo", "title": "Demo", "part": "Part 9", "hours": 1, "summary": "", "outcomes": [], "builds": "", "introduces": ["x"], "lessons": [{"file": "01-idea.md", "minutes": 20}],
        "tutorial": {"minutes": 10}, "lab": {"minutes": 20}, "review": {"minutes": 10}}
CHECK = """#!/bin/sh
# Invented: no compiler. It needs BUILD_ROOT, so a script that would build inside the course fails here.
cd "$(dirname "$0")"; : "${BUILD_ROOT:?a build inside the course}"; mkdir -p "$BUILD_ROOT"; lab=${2:-starter}
if [ "${SAN:-0}" = 1 ] && [ -e "$HOME/no-valgrind" ]; then cat "$HOME/no-valgrind"; exit 1; fi
if grep -q works m$1-*/lab/$lab/lab.hpp; then echo "1/1 passed"; else echo "0/1 passed"; exit 1; fi
"""
# What check.sh prints when a memory checker cannot start. Copied from real runs with CMake 3.31.6, shortened, the path invented; only the last text is taken from check.sh itself.
# message(FATAL_ERROR) breaks the lines, and where it does depends on the words before.
NO_VALGRIND = """CMake Error at /course/code/cmake/Course.cmake:47 (message):
  SAN=1: ASan cannot start on this kernel; install valgrind and matching
  libc6-dbg, or provide a local unpacking (see check.sh).
Call Stack (most recent call first):
"""
NO_CHECKER = {
    "no Valgrind": NO_VALGRIND,
    "Valgrind stops": """  SAN=1: Valgrind smoke test failed (1); install valgrind and matching
  libc6-dbg, or provide a local unpacking (see check.sh):

  valgrind: Fatal error at startup: a function redirection
""",
    "Valgrind crashes": """  SAN=1: Valgrind smoke test failed (Segmentation fault); install valgrind
  and matching libc6-dbg, or provide a local unpacking (see check.sh):
""",
    "Valgrind hangs": """  SAN=1: Valgrind smoke test failed (Process terminated due to timeout);
  install valgrind and matching libc6-dbg, or provide a local unpacking (see
  check.sh):
""",
    "ASan, from the program itself": """AddressSanitizer: CHECK failed: sanitizer_allocator_primary64.h:131 "((kSpaceBeg)) == ((address_range.Init(TotalSpaceSize, PrimaryAllocatorName, kSpaceBeg)))" (0x500000000000, 0xfffffffffffffff4) (tid=775087)
""",
    "ASan, through CMake": """  SAN=1: ASan + UBSan smoke test failed (1):

  AddressSanitizer: CHECK failed: sanitizer_allocator_primary64.h:131
  "((kSpaceBeg)) == ((address_range.Init(TotalSpaceSize,
  PrimaryAllocatorName, kSpaceBeg)))" (0x500000000000, 0xfffffffffffffff4)
  (tid=775210)
""",
    "check.sh finds none": "SAN=1: no memory checker selected (see build/configure.log)\n",
}
# Invented: the same words, but the checker did start.
REAL_FAILURE = {
    "another check in ASan's allocator, and the address elsewhere": """AddressSanitizer: CHECK failed: sanitizer_allocator_primary64.h:700 "((beg)) == ((end))" (0x1, 0x2) (tid=7)
0x500000000000 is located 0 bytes after 4-byte region
""",
    "the package names in other sentences": "This test needs no install.\nvalgrind found a leak and matching blocks\nsee libc6-dbg\n",
}
SITE = """import pathlib, sys
here = pathlib.Path(__file__).parent
if (here / "broken").exists() or (here.parent / ".git").is_dir() and (here.parent.parent / "site-fails-on-main").exists(): sys.exit("the website is broken")
(here / "dist").mkdir(exist_ok=True)
"""
BEGIN = "<!-- hardware status: begin. hermes/scripts/wired.py writes this block, nobody edits it -->"; END = "<!-- hardware status: end -->"
def block(m90, m01="NOT verified. no record yet", first="NOT verified", good=0):
    """The hardware block of the invented course, written out by hand: it must not come from the script that is tested."""
    return f"{BEGIN}\n\n**Hardware: {first}.** Verified on the real hardware: {good} of 2 modules.\n\n| Module | On the real hardware |\n|---|---|\n| 01 | {m01} |\n| {NN} | {m90} |\n\n{END}"
STATUS = f"# Status\n\n{block('NOT verified. no record yet')}\n\nMore text.\n"
COURSE = {
    ".gitignore": "build/\n__pycache__/\nsite/dist/\n", "README.md": "# Demo\n", "STATUS.md": STATUS, "SYLLABUS.md": "", "CONTRACT.md": f"M01 nk/base.hpp\nM{NN} nk/mine.hpp\nM91 nk/later.hpp\n",
    "hermes/BACKLOG.json": json.dumps({"items": [{"module": NN, "kind": "audit", "focus": ""}]}), "qa/STUDENT.md": "How to work.\n", "site/build.py": SITE,
    "content/m01/meta.json": json.dumps({"number": "01", "title": "Start", "introduces": ["int"]}),
    f"content/m{NN}/meta.json": json.dumps(META), f"content/m{NN}/quiz.json": json.dumps(QUIZ), f"content/m{NN}/tutorial.md": "# Tutorial\n", f"content/m{NN}/lab-review.md": "# Walkthrough\n",
    f"content/m{NN}/01-idea.md": "# Idea\n\n## Run it\n\nExpected on the Pi: the red LED lights up.\n\n```text\nExpected on the Pi: inside a listing, so not a promise\n```\n",
    f"content/m{NN}/lab.md": "# Lab\n\n## On the bench\n\nPull the plug.\n",
    "code/check.sh": CHECK, "code/cmake/Course.cmake": "", "code/testing/nktest.hpp": "", "code/tools/tool.sh": "", "code/netkit/include/nk/base.hpp": "// base\n",
    "code/netkit/include/nk/mine.hpp": "// mine\n", "code/netkit/include/nk/later.hpp": "// later\n", "code/m01-start/x.cpp": "",
    f"{CODE}/lab/starter/lab.hpp": "// TODO\n", f"{CODE}/lab/solution/lab.hpp": "// works\n", f"{CODE}/lab/solution/include/nk/mine.hpp": "// mine\n",
}
EXAM = {"task.md": "Do it.\n", "starter/answer.hpp": "// TODO\n", "reference/answer.hpp": "// works\n", "hidden_test.cpp": "// secret\n"}
FAKE_SSH = """#!/usr/bin/env python3
import os, pathlib, subprocess, sys
home = pathlib.Path(__file__).resolve().parent.parent / "bench-home"; cmd = sys.argv[-1]
with open(home / "calls", "a") as f: f.write(cmd + "\\n")
if (home / "no-model").exists() and "device-tree/model" in cmd: sys.exit(255)
if (home / "down").exists() or (home / "breaks").exists() and "check.sh" in cmd: print("ssh: connect: No route to host", file=sys.stderr); sys.exit(255)
sys.exit(subprocess.run(["bash", "-c", cmd.replace("/proc/device-tree/model", str(home / "model"))], cwd=home, env={**os.environ, "HOME": str(home)}).returncode)
"""
FAKE_RSYNC = """#!/usr/bin/env python3
import pathlib, subprocess, sys
home = pathlib.Path(__file__).resolve().parent.parent / "bench-home"
sys.exit(subprocess.run(["/usr/bin/rsync", *[a.replace("bench:", str(home) + "/", 1) if a.startswith("bench:") else a for a in sys.argv[1:]]]).returncode)
"""
# box.py with the compiler replaced.
FAKE_BOX = """import sys
sys.path.insert(0, sys.argv.pop(1)); import box
box.compile_task = lambda nn, answer, tag: ("works" in answer.read_text(), "it does not work")
box.checkers = lambda: None
box.main(sys.argv[1:])
"""

def write(root, files):
    for name, text in files.items():
        p = root / name; p.parent.mkdir(parents=True, exist_ok=True); p.write_text(text)
        if p.suffix == ".sh": p.chmod(0o755)

class Course(unittest.TestCase):
    """main and origin hold the course; the branch course/m90 adds one lesson change and is ready up to the point each test needs."""
    def setUp(self):
        TMP.mkdir(parents=True, exist_ok=True); self.dir = pathlib.Path(tempfile.mkdtemp(dir=TMP, prefix="release-test-")).resolve(); self.addCleanup(shutil.rmtree, self.dir)
        self.main, self.work, self.origin, self.home = (self.dir / n for n in ("course", "course-work", "origin.git", "bench-home")); self.tree = self.work / f"m{NN}"
        write(self.dir, {"bin/ssh": FAKE_SSH, "bin/rsync": FAKE_RSYNC, "box_driver.py": FAKE_BOX, "bench-home/model": "Raspberry Pi 4 Model B Rev 1.5\0", "bench-home/calls": "", "gitconfig": "[user]\nname=t\nemail=t@example.invalid\n[init]\ndefaultBranch=main\n"})
        for n in ("ssh", "rsync"): (self.dir / "bin" / n).chmod(0o755)
        write(self.work / f"exam/m{NN}", EXAM); (self.work / "tmp").mkdir(); (self.dir / "box").mkdir(); self.wiring(False, False)
        keep = {k: v for k, v in os.environ.items() if not k.startswith(("COURSE_", "GIT_", "HERMES_"))}
        self.env = {**keep, "PATH": f"{self.dir}/bin:{os.environ['PATH']}", "COURSE_WORK": str(self.work), "COURSE_TMP": str(self.work / "tmp"), "COURSE_BOX": str(self.dir / "box"), "COURSE_BENCH": "bench", "COURSE_PROFILES": str(self.dir / "profiles"),
                    "GIT_CONFIG_GLOBAL": str(self.dir / "gitconfig"), "GIT_CONFIG_NOSYSTEM": "1", "PYTHONDONTWRITEBYTECODE": "1"}
        write(self.main, COURSE); (self.main / "hermes/scripts").mkdir()
        for f in SCRIPTS.glob("*.py"): shutil.copy(f, self.main / "hermes/scripts")
        for f in ("qa/lint.py", "qa/grade.py", "qa/make_pack.py", "site/embed.py"): shutil.copy(REPO / f, self.main / f)
        p = self.main / "hermes/scripts/pipeline.py"; t = p.read_text(); self.assertEqual(t.count(f'"{APPROVED}"'), 1); p.write_text(t.replace(APPROVED, str(self.origin)))   # only this copy may push into our folder
        self.git("init", "-q", at=self.main); self.git("add", "."); self.git("commit", "-qm", "course"); self.git("init", "-q", "--bare", str(self.origin))
        self.git("remote", "add", "origin", str(self.origin)); self.git("push", "-q", "-u", "origin", "main"); write(self.main, {BASELINE: '{"first": "run"}\n'})
        self.git("worktree", "add", "-q", "-b", f"course/m{NN}", str(self.tree)); self.edit(f"content/m{NN}/01-idea.md", "# Idea", "# A better idea"); self.commit("lesson")

    # --- small tools
    def do(self, *cmd, at=None, code=0, **env):
        r = subprocess.run([str(c) for c in cmd], cwd=at or self.main, env={**self.env, **env}, capture_output=True, text=True, timeout=300); r.all = r.stdout + r.stderr
        if code is not None: self.assertEqual(r.returncode, code, f"{' '.join(map(str, cmd))}\n{r.all}")
        return r
    def git(self, *args, at=None, **kw): return self.do("git", *args, at=at, **kw).stdout.strip()
    def script(self, name, *args, at=None, **kw): at = at or self.tree; return self.do(sys.executable, at / "hermes/scripts" / name, *args, at=at, **kw)
    def box(self, cmd, *who, **kw): return self.do(sys.executable, self.dir / "box_driver.py", self.tree / "hermes/scripts", cmd, NN, *who, at=self.tree, **kw)
    def wired(self, *args, **kw): return self.script("wired.py", *args, **kw)
    def pipeline(self, *args, **kw): return self.script("pipeline.py", *args, at=self.main, **kw)
    def wiring(self, leds, sensor): write(self.work, {"bench.json": json.dumps({"leds_wired": leds, "sensor_wired": sensor, "allow": []})})
    def edit(self, name, old, new, at=None): p = (at or self.tree) / name; t = p.read_text(); self.assertIn(old, t); p.write_text(t.replace(old, new))
    def commit(self, message="work", at=None): self.git("add", ".", at=at or self.tree); self.git("commit", "-qm", message, at=at or self.tree)
    def json(self, name, at=None): return json.loads(((at or self.tree) / name).read_text())
    def put(self, name, data): write(self.tree, {name: json.dumps(data)})
    def news(self): self.edit("STATUS.md", "# Status", "# News", at=self.main)      # the text changes, the hardware block stays

    # --- the steps of a module
    def study(self, wrong=0, lab=True, task=True, who=("blind", "luna", "haiku")):
        for w in who:
            room = self.dir / f"box/m{NN}" / w; good = 12 - wrong if w != "blind" else 3
            write(room, {"answers.json": json.dumps({q["id"]: q["answer"] if i < good else (q["answer"] + 1) % 4 for i, q in enumerate(QUIZ)}), "task/answer.hpp": "// works\n" if task and w != "blind" else "// tried\n"})
            if w != "blind": write(room, {"student_report.json": "{}", f"{CODE}/lab/starter/lab.hpp": "// works\n" if lab else "// tried\n"})
            if w != "blind": self.log(w, pretend_log.everything(room))
    def log(self, who, calls, **kw): return pretend_log.write(self.dir / "profiles", who, self.dir / f"box/m{NN}" / who, calls, **kw)
    def students(self, code=0, **kw): self.box("pack"); self.study(**kw); return self.box("grade", code=code)
    def edit_record(self, who, **fields): name = f"qa/students/m{NN}-{who}.json"; self.put(name, {**self.json(name), **fields})
    def new_task(self): write(self.work / f"exam/m{NN}", {"task.md": "Do something else.\n"})      # so the next pack is another one, and everybody may try again
    def findings(self): self.put(f"qa/findings/m{NN}.json", {"checked": ["all"], "findings": []})
    def bench(self, code=0): return self.script("bench.py", "test", NN, code=code)
    def report(self, *more, code=0): return self.wired("report", NN, "--by", "course-checker", *more, code=code)
    def ready(self):
        """Everything done that can be done without wires."""
        self.students(); self.findings(); self.bench(); self.wired("scan", NN, "--write"); self.report(); self.commit("results")
    def gate(self, code, at=None):
        self.script("gate.py", NN, "--ready", code=code, at=at); g = self.json(f"qa/gates/m{NN}.json"); return {c["check"]: c["state"] for c in g["checks"] if c["state"] != "ok"}, g

class Trial(Course):
    """A trial of a reader counts only if the log shows all of read/ and the lab was handed in. The score never matters for that."""
    LONG = "".join(f"Sentence {i} of a long lesson.\n" + ("\n```cpp\n}\n```\n\n" if i % 9 == 0 else "") for i in range(1, 200))
    def setUp(self):
        super().setUp(); write(self.tree, {f"content/m{NN}/02-long.md": "# Long\n\n" + self.LONG, f"content/m{NN}/03-last.md": "# Last\n\nOne more idea.\n\n## Recap\n\nThat was all.\n"})
        meta = {**META, "lessons": [{"file": f, "minutes": 20} for f in ("01-idea.md", "02-long.md", "03-last.md")]}; self.put(f"content/m{NN}/meta.json", meta); self.commit("three lessons"); self.box("pack"); self.study(who=("blind", "haiku"))
    def room(self, who="luna"): return self.dir / f"box/m{NN}" / who
    def read(self, *names): return [pretend_log.whole(self.room() / "read" / n) for n in names]
    def luna(self, calls=None, lab=True, wrong=0, **kw):
        """Luna's trial: she hands in the quiz and the task, and the log holds these calls, or everything."""
        real, self.log = self.log, lambda *a: None
        try: self.study(who=("luna",), lab=lab, wrong=wrong)
        finally: self.log = real
        if not lab: shutil.copy(self.tree / f"{CODE}/lab/starter/lab.hpp", self.room() / f"{CODE}/lab/starter/lab.hpp")
        return self.log("luna", pretend_log.everything(self.room()) if calls is None else calls, **kw)
    def verdict(self, code, *args): return self.script("trial.py", NN, "luna", *args, code=code).stdout
    def record(self, who="luna"): return self.json(f"qa/students/m{NN}-{who}.json")
    def bytes(self, *who): return {w: (self.tree / f"qa/students/m{NN}-{w}.json").read_bytes() for w in who}
    def rest(self): self.findings(); self.bench(); self.wired("scan", NN, "--write"); self.report(); self.commit("results")
    def rows(self, code): open_, g = self.gate(code); return {k: v for k, v in open_.items() if "luna" in k}, g

    def test_all_read_counts(self):
        name = self.luna(); self.assertIn("luna   counts: read everything, lab handed in", self.verdict(0)); r = self.box("grade"); t = self.record()["trial"]
        self.assertEqual((t["verdict"], t["session"], t["not_opened"], t["opened_in_part"], t["lab_handed_in"]), ("counts", name, [], {}, True)); self.assertNotIn("trial", self.record("blind"))
        self.assertLess(r.stdout.index("haiku  trial counts"), r.stdout.index("quiz")); self.rest(); self.assertEqual(self.rows(0)[0], {})      # every verdict stands before the first score
    def test_one_lesson_missing_is_void_whatever_the_score(self):
        for wrong in (0, 9):
            with self.subTest(wrong=wrong):
                self.luna(self.read("01-idea.md", "02-long.md", "tutorial.md", "lab.md"), wrong=wrong); self.assertIn("luna   void: not opened: read/03-last.md  [", self.verdict(1)); self.box("grade", "luna")
                self.assertEqual((self.record()["trial"]["verdict"], self.record()["trial"]["not_opened"], self.record()["quiz"]["score"]), ("void", ["read/03-last.md"], 12 - wrong)); shutil.rmtree(self.tree / "qa/students")
        self.luna(self.read("01-idea.md", "02-long.md", "tutorial.md", "lab.md")); self.box("grade"); self.rest(); open_, g = self.rows(2)
        self.assertEqual(open_, {"student luna: lab passed": "no verdict", "student luna: quiz 10 of 12 or better": "no verdict"}); self.assertIn("void", next(c["detail"] for c in g["checks"] if "luna" in c["check"]))
        for f in ("tutorial.md", "lab.md"): self.luna([c for c in pretend_log.everything(self.room()) if not c[1]["path"].endswith(f)]); self.assertIn(f"void: not opened: read/{f}  [", self.verdict(1))
    def test_a_file_cut_off_by_the_tool_was_read_in_part(self):
        long = self.room() / "read/02-long.md"; others = self.read("01-idea.md", "03-last.md", "tutorial.md", "lab.md"); n = len(long.read_text().splitlines()); text = long.read_text()
        self.luna([*others, pretend_log.whole(long, cut=100)]); self.assertIn(f"void: opened in part: read/02-long.md (not shown: lines 101-{n})", self.verdict(1)); self.box("grade", "luna"); self.assertEqual(self.record()["trial"]["opened_in_part"], {"read/02-long.md": f"not shown: lines 101-{n}"})
        self.luna([*others, pretend_log.whole(long, cut=100), pretend_log.whole(long, first=101)]); self.verdict(0)                               # read on where the tool stopped
        self.luna([*others, pretend_log.whole(long, last=n - 1), pretend_log.whole(long, first=n)]); self.verdict(0)                              # the last line alone
        self.luna([*others, pretend_log.shell("cat read/02-long.md", text)]); self.verdict(0); self.luna([*others, pretend_log.shell("cat -n read/02-long.md", "".join(f"{i:6}\t{l}\n" for i, l in enumerate(text.splitlines(), 1)))]); self.verdict(0)
        cut = text[:2000] + "\n\n... [OUTPUT TRUNCATED - 9 chars omitted out of 99 total] ...\n\n" + text[-2000:]
        self.luna([*others, pretend_log.shell("cat read/*", cut)]); self.assertIn("opened in part: read/02-long.md", self.verdict(1))
        self.luna([*others, pretend_log.shell("head -c 20 read/02-long.md", text[:20])]); self.verdict(1)
        self.luna([*self.read("01-idea.md", "02-long.md", "tutorial.md", "lab.md"), pretend_log.shell("grep '^#' read/*.md", "# Last\n## Recap\n")]); self.assertIn("void: not opened: read/03-last.md  [", self.verdict(1))      # headings are not a lesson
        self.luna([*self.read("01-idea.md", "02-long.md", "tutorial.md", "lab.md"), pretend_log.shell("ls read", "03-last.md\n")]); self.assertIn("not opened: read/03-last.md", self.verdict(1))
    def test_a_line_that_hermes_masked_was_shown(self):
        """Hermes hides what looks like a secret, in read_file and in the shell. The reader read the line all the same. A line that is missing is still named."""
        secret = {"Set-Cookie: user=admin": "Set-Cookie: ***", "Go to `http://good.example@evil.example/` and look.": "Go to `http://***@evil.example/` and look.", "key = abcdef0123456789wxyz;": "key = abcdef...wxyz;",
                  "token ghp_0123456789 here": "token «redacted:ghp_…» here", "call +4915112345678 now": "call +491****5678 now", "a=one b=two, three": "a=*** b=***, three"}
        name = f"content/m{NN}/03-last.md"; write(self.tree, {name: "# Last\n\nOne more idea.\n" + "".join(f"{l}\n" for l in secret) + "\nPairs: one,two,\nThat was all.\n"}); self.commit("secrets"); self.box("pack"); self.study(who=("blind", "haiku"))
        last = self.room() / "read/03-last.md"; text = last.read_text(); others = self.read("01-idea.md", "02-long.md", "tutorial.md", "lab.md"); n = {l: i for i, l in enumerate(text.splitlines(), 1)}
        def hide(t):
            for l, m in {**secret, "Pairs: one,two,": "Pairs: ***,***,"}.items(): t = t.replace(l, m)
            return t
        def file(t, **kw): tool, asked, r = pretend_log.whole(last, **kw); return tool, asked, {**r, "content": t(r["content"])}
        def cat(t, command="cat read/03-last.md"): return pretend_log.shell(command, t)
        numbered = "".join(f"{i:6}\t{l}\n" for i, l in enumerate(text.splitlines(), 1))
        for call in (file(hide), cat(hide(text)), cat(hide(numbered), "cat -n read/03-last.md")): self.luna([*others, call]); self.verdict(0)
        for l, m in secret.items():      # gone, cut short, or with other words around the mask: not shown
            for bad in ("", m[:-4], "x" + m, m + " x"):
                for call in (file(lambda t: hide(t).replace(m, bad)), cat(hide(text).replace(m, bad))):
                    with self.subTest(line=l, instead=bad, tool=call[0]): self.luna([*others, call]); self.assertIn(f"void: opened in part: read/03-last.md (not shown: lines {n[l]})", self.verdict(1))
        for bad in ("One mo...idea.", "One more...idea."): self.luna([*others, file(lambda t: t.replace("One more idea.", bad))]); self.assertIn("(not shown: lines 3)", self.verdict(1))      # shortened, not masked
        self.luna([*others, file(lambda t: t.replace("key = abcdef0123456789wxyz;", "key = abcdef012345...wxyz;"))]); self.assertIn("(not shown: lines 6)", self.verdict(1))      # a mask hides more than four letters
        self.luna([*others, cat("Set-Cookie: ***\nGo to `http://***@evil.example/` and look.\n", "grep : read/*")]); self.assertIn("void: not opened: read/03-last.md  [", self.verdict(1))      # masked lines alone prove nothing
    def test_a_note_after_the_answer(self):
        """Hermes writes a warning after the JSON of an answer. The answer is still an answer."""
        note = "\n\n[Tool loop warning: same_tool_failure_warning; count=3; try something else.]"; add = lambda calls: [(tool, asked, json.dumps(r) + note) for tool, asked, r in calls]
        self.luna(add(pretend_log.everything(self.room()))); self.verdict(0); last = self.room() / "read/03-last.md"; others = self.read("01-idea.md", "02-long.md", "tutorial.md", "lab.md")
        self.luna([*others, *add([pretend_log.shell("cat read/03-last.md", last.read_text())])]); self.verdict(0); self.luna([*others, *add([pretend_log.whole(last, cut=3)])]); self.assertIn("opened in part: read/03-last.md (not shown: lines 5-7)", self.verdict(1))
        self.luna([*pretend_log.everything(self.room()), *add([("kanban_complete", {}, {"ok": True})])], finished=False); self.verdict(0)
        for start in ("7 lessons\n", "{}\n"): self.luna([*others, ("terminal", {}, start + last.read_text())]); self.verdict(0)      # an answer that is no JSON stays a text
    def test_no_lab_is_void(self):
        self.luna(lab=False); self.assertIn("luna   void: no lab handed in", self.verdict(1)); self.box("grade"); self.assertEqual((self.record()["trial"]["verdict"], self.record()["quiz"]["score"], self.record()["lab_verified"]), ("void", 12, None))
        self.rest(); self.assertEqual(set(self.rows(2)[0].values()), {"no verdict"})
    def test_without_a_log_there_is_no_verdict(self):
        def none(why):
            self.assertIn("luna   no verdict: ", self.verdict(2)); self.assertIn(why, self.verdict(2)); r = self.box("grade", code=2); self.assertIn("not every reader has a verdict", r.stderr); self.assertNotIn("luna   quiz", r.stdout)
            self.assertFalse((self.tree / f"qa/students/m{NN}-luna.json").exists()); self.assertEqual(self.record("haiku")["trial"]["verdict"], "counts")
        self.luna(); db = self.dir / "profiles/course-luna/state.db"; db.unlink(); none("cannot be read")
        db.write_bytes(b"not a database, but long enough to be looked at" * 40); none("cannot be read"); db.write_bytes(b""); none("cannot be read"); db.unlink()
        self.luna(start=1000.0); none("no session of luna since the room was filled")
        self.luna([]); none("holds no answer of any tool")
        self.luna(finished=False); none("ended before the card was finished"); self.luna(finished=False, ended=False); none("still at work")
        self.luna([*pretend_log.everything(self.room()), ("kanban_complete", {}, {"ok": False, "error": "the board did not answer"})], finished=False); none("ended before the card was finished")
        self.luna(); self.edit_room("read/01-idea.md"); self.assertIn("is not what box.py put there", self.verdict(2))
    def edit_room(self, name): f = self.room() / name; f.write_text(f.read_text() + "One more line.\n")
    def test_only_the_last_trial_in_the_room_is_judged(self):
        self.luna(finished=False); self.luna(self.read("lab.md")); self.assertIn("void", self.verdict(1))                                       # what an earlier run read, this reader does not know
        first = self.luna(self.read("01-idea.md", "02-long.md", "03-last.md"), finished=False); self.luna(self.read("tutorial.md", "lab.md"), parent=first); self.verdict(0)      # one long session, continued by Hermes
    def test_rerun_of_one_room(self):
        self.luna(self.read("lab.md")); self.box("grade"); void = self.record(); others = self.bytes("blind", "haiku"); m = self.json(f"packs/m{NN}.json", at=self.work)
        kept = {p: (p.read_bytes(), p.stat().st_mtime_ns) for w in ("blind", "haiku") for p in self.room(w).rglob("*") if p.is_file()}; mine = self.bytes("luna")
        self.assertIn("filled again from pack", self.box("pack", "luna").stdout); after = self.json(f"packs/m{NN}.json", at=self.work); self.assertFalse((self.room() / "answers.json").exists()); self.assertEqual(self.bytes("luna"), mine)
        self.assertEqual({k: v for k, v in after.items() if k != "filled"}, {k: v for k, v in m.items() if k != "filled"}); self.assertEqual({w: after["filled"][w] for w in ("blind", "haiku")}, {w: m["filled"][w] for w in ("blind", "haiku")})
        self.assertIn("no session of luna since", self.verdict(2)); self.box("grade", "luna", code=2); self.assertEqual(self.bytes("luna"), mine)      # the void trial is not taken for the new one
        self.luna(wrong=1); r = self.box("grade", "luna"); self.assertNotIn("haiku", r.stdout); self.assertEqual(self.bytes("blind", "haiku"), others); self.assertEqual(kept, {p: (p.read_bytes(), p.stat().st_mtime_ns) for p in kept})
        new = self.record(); self.assertEqual((new["trial"]["verdict"], new["quiz"]["score"], new["evidence"]["pack_id"]), ("counts", 11, void["evidence"]["pack_id"]))
        self.assertEqual(new["void_trials"], [{k: v for k, v in void.items() if k != "report"}]); self.box("grade", "luna"); self.assertEqual(len(self.record()["void_trials"]), 1); self.rest(); self.assertEqual(self.rows(0)[0], {})
    def test_a_trial_that_counts_is_never_repeated(self):
        self.luna(wrong=5); self.box("grade"); mine = self.bytes("luna"); self.assertIn("never repeated", self.box("pack", "luna", code=1).stderr); self.assertTrue((self.room() / "answers.json").exists())
        self.box("pack"); self.study(); r = self.box("grade", code=2); self.assertIn("luna   not graded: luna has a trial with this pack that counts", r.stdout); self.assertEqual(self.bytes("luna"), mine)      # all rooms again from the same pack is no way around it
    def test_two_void_trials_are_for_mike(self):
        self.luna(lab=False); self.box("grade"); self.box("pack", "luna"); self.luna(lab=False); self.assertIn("block the card for Mike", self.box("grade", "luna").stdout); mine = self.bytes("luna")
        self.assertEqual(len(self.record()["void_trials"]), 1); self.assertIn("block the card for Mike", self.box("pack", "luna", code=1).stderr); self.luna(); self.box("grade", "luna", code=2); self.assertEqual(self.bytes("luna"), mine)
        self.new_task(); self.box("pack"); self.study(); self.box("grade"); self.assertEqual((self.record()["trial"]["verdict"], len(self.record()["void_trials"])), ("counts", 2))      # another pack, another trial. The void ones stay
    def test_a_room_is_not_emptied_under_a_trial(self):
        self.luna(self.read("lab.md")); self.assertIn("not on record yet", self.box("pack", "luna", code=1).stderr); self.box("grade"); self.box("pack", "luna")
        self.luna(finished=False, ended=False); self.assertIn("still at work", self.box("pack", "luna", code=2).stderr); self.assertTrue((self.room() / "answers.json").exists())
        self.luna(finished=False); self.box("pack", "luna"); self.box("pack", "blind", code=1); self.box("grade", "nobody", code=1)      # a provider's limit is no trial
    def test_the_gate_wants_the_word_counts(self):
        self.luna(); self.box("grade"); self.rest(); good = self.record(); t = good["trial"]
        def says(state, **fields): self.put(f"qa/students/m{NN}-luna.json", {**good, **fields}); self.commit(); self.assertEqual(set(self.rows(2)[0].values()), {state}, fields)
        says("no verdict", trial={**t, "verdict": "no verdict"}); says("no verdict", trial={**t, "verdict": "void"})
        for v in (None, "counts", {}, {**t, "verdict": "Counts"}, {**t, "verdict": True}, {**t, "not_opened": ["read/lab.md"]}, {**t, "lab_handed_in": None}): says("malformed", trial=v)
        del good["trial"]; says("missing"); self.assertIn("doesn't say whether luna read", self.script("evidence.py", NN).stdout)
    def test_records_from_before_the_rule(self):
        """main gets the rule after a module was published with records that know no trial. In every history HEAD is a branch of its own, as in a module's folder."""
        self.luna(); self.box("grade"); self.rest(); self.gate(0); trial = self.tree / "hermes/scripts/trial.py"; rule = trial.read_text(); f = self.tree / f"qa/students/m{NN}-luna.json"; gate = self.tree / f"qa/gates/m{NN}.json"; passed = gate.read_text()
        for w in ("luna", "haiku"): r = self.record(w); del r["trial"]; self.put(f"qa/students/m{NN}-{w}.json", r)
        good = f.read_bytes(); other = good.replace(b'"score": 12', b'"score": 11'); self.assertNotEqual(good, other)
        def git(*a): return self.git(*a, at=self.tree)
        def step(message, record=good, with_rule=False, ready=passed):
            f.write_bytes(record); gate.write_text(ready); trial.unlink(missing_ok=True)
            if with_rule: trial.write_text(rule)
            git("add", "-A"); git("commit", "-qm", message, "--allow-empty"); return git("rev-parse", "HEAD")
        def luna(main): git("update-ref", "refs/heads/main", main); trial.write_text(rule); return next(l for l in self.script("evidence.py", NN).stdout.splitlines() if l.startswith("luna"))
        def start(name): git("checkout", "-q", "-f", "--orphan", name)
        start("a"); published = step("published"); self.assertEqual(luna(published), "luna   current")                                          # main has no rule yet
        landed = step("the rule", with_rule=True); self.assertEqual(luna(landed), "luna   current"); self.assertEqual(self.gate(0)[0], {"wired checks done": "deferred"})
        step("another record", other, True); self.assertIn("missing", luna(landed)); self.assertIn("missing", luna(git("rev-parse", "HEAD")))        # later than the rule, on a branch or on main
        away = step("rule away", other); again = step("rule back", other, True); self.assertNotEqual(away, again); self.assertIn("missing", luna(again))      # nothing new gets in that way
        start("b"); old = step("nothing published", ready="{}"); side = step("the rule, on its own branch", with_rule=True, ready="{}"); git("checkout", "-q", "-f", "--detach", old); published = step("published meanwhile")
        merged = git("commit-tree", f"{side}^{{tree}}", "-p", published, "-p", side, "-m", "land the rule"); self.assertEqual(luna(merged), "luna   current"); self.assertIn("missing", luna(side))
        start("c"); step("gate did not pass", ready=passed.replace('"passed": true', '"passed": false')); self.assertIn("missing", luna(step("the rule", with_rule=True)))

class Evidence(Course):
    """A result counts only for the version it was made from."""
    def test_current_results_pass_and_say_what_they_belong_to(self):
        self.ready(); open_, g = self.gate(0)
        self.assertEqual(g["revision"], self.git("rev-parse", "HEAD", at=self.tree)); self.assertTrue(g["source"].startswith("sha256:")); self.assertEqual(open_, {"wired checks done": "deferred"})
        e = self.json(f"qa/students/m{NN}-luna.json")["evidence"]; self.assertEqual(set(e["handed_in"]), {"quiz", "task", "lab"}); self.assertRegex(e["pack_id"], r"^[0-9a-f]{32}$")
    def test_a_changed_lesson_makes_student_results_stale(self):
        self.ready(); self.edit(f"content/m{NN}/01-idea.md", "better", "new"); self.commit(); open_, g = self.gate(2)
        self.assertEqual({v for k, v in open_.items() if "student" in k or "blind" in k}, {"stale"}); self.assertEqual(open_["bench verdict by a checker"], "stale"); self.assertFalse(g["passed"])
    def test_a_changed_answer_key_makes_the_quiz_stale(self):
        self.ready(); q = self.json(f"content/m{NN}/quiz.json"); q[0]["answer"], q[1]["answer"] = q[1]["answer"], q[0]["answer"]; self.put(f"content/m{NN}/quiz.json", q); self.commit()
        self.assertEqual(self.gate(2)[0]["student luna: quiz 10 of 12 or better"], "stale")
    def test_the_walkthrough_is_not_in_the_pack(self):
        self.ready(); self.edit(f"content/m{NN}/lab-review.md", "Walk", "Long walk"); self.report(); self.commit(); self.assertEqual(self.gate(0)[0], {"wired checks done": "deferred"})
    def test_changed_code_makes_the_pi_tests_stale(self):
        self.ready(); self.edit(f"{CODE}/lab/solution/lab.hpp", "works", "works better"); self.commit(); self.assertEqual(self.gate(2)[0]["ordinary tests passed on the bench Pi"], "stale")
    def test_a_result_without_a_version_is_missing(self):
        self.ready(); r = self.json(f"qa/students/m{NN}-haiku.json"); del r["evidence"]; self.put(f"qa/students/m{NN}-haiku.json", r); self.commit(); self.assertEqual(self.gate(2)[0]["student haiku: lab passed"], "missing")
    def test_no_result_is_missing(self):
        self.ready(); (self.tree / f"qa/students/m{NN}-blind.json").unlink(); (self.tree / f"qa/bench/m{NN}-tests.json").unlink(); self.commit(); open_ = self.gate(2)[0]
        self.assertEqual((open_["blind quiz 6 of 12 or less"], open_["ordinary tests passed on the bench Pi"]), ("missing", "missing"))
    def test_wrong_answers_fail(self):
        self.ready(); self.new_task(); self.students(wrong=3, task=False); self.edit_record("luna", lab_verified=False); self.commit(); open_ = self.gate(1)[0]
        self.assertEqual({open_[k] for k in ("student luna: lab passed", "student luna: quiz 10 of 12 or better", "a student passed the new task")}, {"failed"})
    def test_a_student_who_stopped_half_way_did_not_fail(self):
        self.ready(); self.new_task(); r = self.students(who=("blind", "luna"), code=2); self.assertIn("haiku  trial no verdict: no session", r.stdout); self.commit(); open_ = self.gate(2)[0]
        self.assertEqual({v for k, v in open_.items() if "haiku" in k}, {"stale"}); self.assertNotIn("a student passed the new task", open_)
    def test_a_new_hidden_task_makes_old_results_stale(self):
        self.ready(); write(self.work / f"exam/m{NN}", {"hidden_test.cpp": "// another secret\n"}); self.box("pack"); self.assertEqual(self.gate(2)[0]["student luna: lab passed"], "stale")
    def test_the_same_pack_again_keeps_its_results(self): self.ready(); self.box("pack"); self.gate(0)
    def test_nothing_of_the_hidden_task_is_in_the_records(self):
        self.ready(); private = self.json(f"packs/m{NN}.json", at=self.work)["exam"].split(":")[1]
        for f in (self.tree / "qa").rglob("*.json"): self.assertNotIn(private, f.read_text()); self.assertNotIn("secret", f.read_text())
    def test_grading_refuses_rooms_of_another_version(self):
        self.box("pack"); self.study()
        def refused(why): r = self.box("grade", code=2); self.assertIn(why, r.stderr); self.assertFalse((self.tree / "qa/students").exists())
        write(self.work / f"exam/m{NN}", {"hidden_test.cpp": "// changed\n"}); refused("hidden task"); write(self.work / f"exam/m{NN}", EXAM)
        self.edit(f"content/m{NN}/01-idea.md", "better", "new"); refused("changed since its rooms"); self.edit(f"content/m{NN}/01-idea.md", "new", "better")
        q = self.dir / f"box/m{NN}/luna/quiz_questions.json"; t = q.read_text(); q.write_text(t.replace("question 0", "easy")); refused("is not what box.py put there"); q.write_text(t)
        (self.work / f"packs/m{NN}.json").unlink(); refused("nobody knows which version")
    def test_a_record_counts_only_for_its_own_student_and_module(self):
        self.ready(); luna, haiku = (self.json(f"qa/students/m{NN}-{w}.json") for w in ("luna", "haiku")); self.put(f"qa/students/m{NN}-haiku.json", luna); self.commit(); open_, g = self.gate(2)
        self.assertEqual({k: v for k, v in open_.items() if "student" in k}, {"student haiku: lab passed": "missing", "student haiku: quiz 10 of 12 or better": "missing"}); self.assertIn("record of luna", next(c["detail"] for c in g["checks"] if "haiku" in c["check"]))
        self.put(f"qa/students/m{NN}-haiku.json", {**haiku, "module": "01"}); self.commit(); self.assertEqual(self.gate(2)[0]["student haiku: lab passed"], "missing")
        self.put(f"qa/students/m{NN}-haiku.json", haiku); self.commit(); self.gate(0)
    def test_a_result_that_cannot_be_right_is_malformed(self):
        """Python counts the text "false" as true and True as 1, so each value is checked before anything is compared with it."""
        self.students(); f = self.tree / f"qa/students/m{NN}-haiku.json"; good = f.read_text()
        write(self.dir, {"ask.py": f"import sys; sys.path.insert(0, 'hermes/scripts'); import evidence\nfor field in evidence.PARTS:\n    r = evidence.record('{NN}', 'haiku'); p = evidence.problem('{NN}', 'haiku', r); a = p or evidence.answer(r, field); print(a[0], a[1] if a[0] == 'ok' else '')"})
        def states(text): f.write_text(text); return self.do(sys.executable, "-B", self.dir / "ask.py", at=self.tree).stdout.split("\n")[:3]       # quiz, new task, lab
        def after(change): r = json.loads(good); change(r); return states(json.dumps(r))
        def put(*path, value):
            def change(r):
                for k in path[:-1]: r = r[k]
                r[path[-1]] = value
            return change
        self.assertEqual(states(good), ["ok 12", "ok True", "ok True"]); self.assertEqual(after(put("quiz", "score", value=0))[0], "ok 0"); self.assertEqual(after(put("lab_verified", value=False))[2], "ok False")
        for i, field in ((1, "transfer_passed"), (2, "lab_verified")):
            for v in ("false", "true", 1, 0, [], {}): self.assertEqual(after(put(field, value=v))[i], "malformed ", v)
        for v in (13, -1, True, 12.0, "12", None): self.assertEqual(after(put("quiz", "score", value=v))[0], "malformed ", v)
        for v in (10, None, True): self.assertEqual(after(put("quiz", "of", value=v))[0], "malformed ", v)
        for v in ([], {}, "12", 12, False): self.assertEqual(after(put("quiz", value=v))[0], "malformed ", v)
        for i, (field, part) in enumerate((("quiz", "quiz"), ("transfer_passed", "task"), ("lab_verified", "lab"))):
            self.assertEqual(after(lambda r: r["evidence"]["handed_in"].remove(part))[i], "malformed ", part); self.assertEqual(after(lambda r: r.pop(field))[i], "missing ", part); self.assertEqual(after(put(field, value=None))[i], "no verdict ", part)
        for v in (None, "quiz task lab", ["quiz", "quiz", "task", "lab"], ["quiz", "exam"], [["quiz"]], {"quiz": 1}): self.assertEqual(after(put("evidence", "handed_in", value=v)), ["malformed "] * 3, v)
        for change in (put("evidence", value="yes"), put("evidence", "pack_id", value=5), put("evidence", "revision", value=5)): self.assertEqual(after(change), ["malformed "] * 3)
        for text, state in (("[1]", "malformed "), ("[]", "malformed "), ("false", "malformed "), (good[:-9], "malformed "), ("", "malformed "), ("null", "missing "), ("{}", "missing ")): self.assertEqual(states(text), [state] * 3, text)
    def test_the_gate_counts_only_real_results(self):
        self.ready(); task = "a student passed the new task"; files = {w: f"qa/students/m{NN}-{w}.json" for w in ("luna", "haiku")}; good = {w: self.json(f) for w, f in files.items()}
        def with_(luna, haiku, code): self.put(files["luna"], {**good["luna"], **luna}); self.put(files["haiku"], {**good["haiku"], **haiku}); self.commit(); return self.gate(code)
        self.assertNotIn(task, with_({}, {"transfer_passed": "false"}, 0)[0])                   # one real success is enough
        open_, g = with_({"transfer_passed": False}, {"transfer_passed": "true"}, 2); self.assertEqual(open_[task], "malformed"); self.assertIn("not true or false", next(c["detail"] for c in g["checks"] if c["check"] == task))
        self.assertEqual(with_({"transfer_passed": False}, {"transfer_passed": False}, 1)[0][task], "failed"); self.assertNotIn(task, with_({"transfer_passed": False}, {}, 0)[0])
        open_ = with_({"lab_verified": "false"}, {"quiz": {**good["haiku"]["quiz"], "score": 13}}, 2)[0]; self.assertEqual((open_["student luna: lab passed"], open_["student haiku: quiz 10 of 12 or better"]), ("malformed", "malformed"))
        self.commit("gate"); self.assertIn("malformed", self.pipeline("merge", NN, code=1).stderr); (self.tree / files["haiku"]).write_text("{ half a rec"); self.put(files["luna"], good["luna"]); self.commit()
        r = self.script("gate.py", NN, "--ready", code=2); self.assertNotIn("Traceback", r.all); self.assertIn("not JSON", r.all)
    def test_evidence_that_cannot_be_read_is_malformed(self):
        """After a green gate, one committed file is damaged. The gate names the file and the reason, its record is about this version, and a repaired file counts again."""
        self.ready(); self.gate(0); self.commit("gate"); record = self.tree / f"qa/gates/m{NN}.json"
        rows = {f"qa/students/m{NN}-haiku.json": ("student haiku: lab passed", "student haiku: quiz 10 of 12 or better"), f"qa/findings/m{NN}.json": ("findings file is valid", "no open blocker or major finding"),
                **{f"qa/{f}.json": ("bench and wired records",) for f in (f"bench/m{NN}", f"bench/m{NN}-tests", f"wired/m{NN}")}}
        for name, slots in rows.items():
            f = self.tree / name; good = f.read_bytes()
            for data, why in ((b'{"note": "\xff", ' + good[1:], "is not UTF-8 text: byte 0xff at position 10"), (good[:-9], "is not JSON"), (b"[1]", "holds [1], not a set of fields")):
                with self.subTest(name, why=why):
                    f.write_bytes(data); self.commit("damaged"); r = self.script("gate.py", NN, "--ready", code=2); g = json.loads(record.read_text()); found = {c["check"]: c for c in g["checks"]}
                    self.assertNotIn("Traceback", r.all); self.assertIn(f"{name} {why}", r.stdout); self.assertEqual((g["passed"], g["hardware_verified"], g["revision"]), (False, False, self.git("rev-parse", "HEAD", at=self.tree)))
                    for slot in ("the evidence can be read", *slots): self.assertEqual(found[slot]["state"], "malformed", slot); self.assertIn(f"{name} {why}", found[slot]["detail"])
                    self.assertTrue(found["the evidence is in the commit"]["ok"]); self.assertNotIn("Traceback", self.wired("claim", NN, code=1).all)
            f.write_bytes(good); self.commit("repaired")
            if "wired" not in name: self.gate(0); self.commit("gate")
        self.assertIn("cannot be read in", next(c["detail"] for c in self.gate(1)[1]["checks"] if c["check"] == "register of wired checks is valid"))      # half a register in the history: a failure may have been in the other half
    def test_a_repaired_register_counts_again(self):
        self.ready(); f = self.tree / f"qa/wired/m{NN}.json"; good = f.read_bytes(); f.write_bytes(b'{"note": "\xff", ' + good[1:]); self.commit("damaged"); self.gate(2); f.write_bytes(good); self.commit("repaired"); self.gate(0)
        d = json.loads(good); d["checks"][0]["status"] = "failed"; f.write_bytes(json.dumps(d).encode()[:-1] + b', "note": "\xff"}'); self.commit("a failure in a damaged file"); f.write_bytes(good); self.commit("and gone"); self.assertEqual(self.gate(1)[0]["register of wired checks is valid"], "failed")
    def test_evidence_that_cannot_be_read_must_still_be_the_committed_one(self):
        self.ready(); name = f"qa/students/m{NN}-haiku.json"; f = self.tree / name; good = f.read_bytes(); f.write_bytes(b'{"note": "\xff"}'); self.commit("damaged"); f.write_bytes(b'{"note": "\xfe"}')      # both would read as the same text with a replacement character
        open_ = self.gate(1)[0]; self.assertEqual((open_["the evidence is in the commit"], open_["everything is committed"], open_["the evidence can be read"]), ("failed", "failed", "malformed"))
        self.git("rm", "-q", "--cached", name, at=self.tree); self.git("commit", "-qm", "lost", at=self.tree); (self.main / ".git/info/exclude").write_text("qa/students/\n"); f.write_bytes(b""); open_ = self.gate(1)[0]; self.assertEqual((open_["the evidence is in the commit"], open_["the evidence can be read"]), ("failed", "malformed"))
        f.write_bytes(good); self.assertEqual(self.gate(1)[0]["the evidence is in the commit"], "failed")
    def test_half_a_character_does_not_stop_the_record(self):
        self.ready(); f = self.tree / f"qa/students/m{NN}-haiku.json"; r = json.loads(f.read_text()); r["student"] = "\ud800"; f.write_text(json.dumps(r)); self.commit(); self.assertFalse(self.gate(2)[1]["passed"])
    def test_a_gate_that_breaks_off_leaves_no_old_answer(self):
        self.ready(); self.gate(0); self.commit("gate"); self.broken_git('" $* " == *" log "*', "echo 'object missing' >&2; exit 128"); self.assertIn("object missing", self.script("gate.py", NN, "--ready", code=1).stderr); self.assertFalse((self.tree / f"qa/gates/m{NN}.json").exists())
        (self.dir / "bin/git").unlink(); self.gate(0)
    def test_a_changed_hidden_task_counts_without_a_new_pack(self):
        self.ready(); exam = self.work / f"exam/m{NN}"; old = (exam / "hidden_test.cpp").stat(); self.gate(0); self.commit("gate")
        write(exam, {"hidden_test.cpp": "// Secret\n"}); os.utime(exam / "hidden_test.cpp", ns=(old.st_atime_ns, old.st_mtime_ns)); self.assertEqual((exam / "hidden_test.cpp").stat().st_size, old.st_size)      # same size and date, other content
        open_, g = self.gate(2); self.assertEqual({v for k, v in open_.items() if "student" in k or "blind" in k}, {"stale"}); self.assertIn("attest", next(c["detail"] for c in g["checks"] if "luna" in c["check"]))
        self.assertIn("not the one in the rooms", self.script("evidence.py", "attest", NN, code=2).stderr); self.commit("gate"); self.assertIn("out of date", self.pipeline("merge", NN, code=1).stderr)
        write(exam, {"hidden_test.cpp": EXAM["hidden_test.cpp"]}); self.gate(2); self.assertIn("unchanged since pack", self.script("evidence.py", "attest", NN).stdout); self.gate(0)      # put back: the checker says so, and nobody has to study again
        (exam / "task.md").unlink(); self.gate(2); self.script("evidence.py", "attest", NN, code=2)
    def test_no_attestation_is_no_result(self):
        self.ready(); f = self.work / f"packs/m{NN}.json"; m = json.loads(f.read_text()); del m["exam_state"]; f.write_text(json.dumps(m)); self.assertEqual(self.gate(2)[0]["a student passed the new task"], "stale")
    def test_the_gate_never_opens_the_hidden_task(self):
        self.ready(); files = [p for p in (self.work / f"exam/m{NN}").rglob("*") if p.is_file()]; state = [p.stat().st_ctime_ns for p in files]
        write(self.dir, {"watch.py": "import runpy, sys\nexam = sys.argv.pop(1)\ndef look(event, args):\n    if event == 'open' and exam in str(args[0]): print('OPENED', args[0], file=sys.stderr)\nsys.addaudithook(look); sys.argv.pop(0); sys.path.insert(0, 'hermes/scripts'); runpy.run_path(sys.argv[0], run_name='__main__')\n"})
        def opened(*cmd): return self.do(sys.executable, self.dir / "watch.py", self.work / "exam", *cmd, at=self.tree, code=0).stderr.count("OPENED")
        self.assertEqual(opened("hermes/scripts/gate.py", NN, "--ready"), 0); self.assertEqual(opened("hermes/scripts/evidence.py", NN), 0); self.assertEqual(opened("hermes/scripts/evidence.py", "attest", NN), 4); self.assertEqual([p.stat().st_ctime_ns for p in files], state)
    def broken_git(self, when, do):
        """A git that does something else, once or always, when the shell condition `when` is true."""
        write(self.dir, {"bin/git": f'#!/bin/bash\nif [[ {when} ]]; then {do}; fi\nexec {shutil.which("git")} "$@"\n'}); (self.dir / "bin/git").chmod(0o755)
    def test_a_git_that_does_not_answer_is_not_a_clean_tree(self):
        self.ready(); fails = "echo 'index unreadable' >&2; exit 128"
        for when, names in (('" $* " == *" status "*', {"no files outside this module", "everything is committed"}), ('" $* " == *" ls-files -co --exclude-standard "', {"no compiled programs in git", "no private keys or tokens"})):
            self.broken_git(when, fails); open_, g = self.gate(2); self.assertFalse(g["passed"]); self.assertLessEqual(names, {k for k, v in open_.items() if v == "no verdict"}); (self.dir / "bin/git").unlink()
    def test_a_commit_during_the_gate_is_noticed(self):
        self.ready(); real = shutil.which("git"); start = self.git("rev-parse", "HEAD", at=self.tree); once = self.dir / "once"      # at the first look at git log all student records have been read
        self.broken_git(f'" $* " == *" log "* && ! -e {once}', f'touch {once}; {real} -C {self.tree} rm -q qa/students/m{NN}-haiku.json; {real} -C {self.tree} commit -qm "QA only"')
        open_, g = self.gate(1); self.assertTrue(once.exists()); self.assertEqual(open_["nothing changed while the gate ran"], "failed"); self.assertEqual(g["revision"], start)
    def test_evidence_that_git_ignores_is_not_committed(self):
        self.ready(); name = f"qa/students/m{NN}-haiku.json"; self.git("rm", "-q", "--cached", name, at=self.tree); self.git("commit", "-qm", "lost", at=self.tree); (self.main / ".git/info/exclude").write_text("qa/students/\n")
        self.assertEqual(self.git("status", "--porcelain", at=self.tree), ""); self.assertEqual(self.gate(1)[0]["the evidence is in the commit"], "failed")
    def test_uncommitted_work_is_not_ready(self): self.ready(); write(self.tree, {f"content/m{NN}/notes.txt": "x"}); self.assertEqual(self.gate(1)[0]["everything is committed"], "failed")
    def test_fingerprints(self):
        def now(part="source", *rev): return self.do(sys.executable, "-B", self.dir / "fp.py", part, *rev, at=self.tree).stdout
        write(self.dir, {"fp.py": f"import sys; sys.path.insert(0, 'hermes/scripts'); import evidence; print(evidence.fingerprint('{NN}', *sys.argv[1:]))"}); a, c = now(), now("code")
        self.assertEqual(a, now("source", "HEAD")); self.edit("code/netkit/include/nk/later.hpp", "later", "changed"); self.assertEqual(a, now())          # module 91's header: this module cannot use it
        self.edit(f"content/m{NN}/lab.md", "plug", "cord"); self.assertNotEqual(a, now()); self.assertEqual(c, now("code")); self.edit("code/netkit/include/nk/base.hpp", "base", "changed"); self.assertNotEqual(c, now("code"))
        self.commit(); self.assertEqual(now(), now("source", "HEAD")); b = now(); (self.tree / f"{CODE}/lab/solution/lab.hpp").chmod(0o755); self.assertNotEqual(b, now())
    def test_the_build_gate_names_its_version(self): self.script("gate.py", NN); g = self.json(f"qa/gates/m{NN}.json"); self.assertEqual((g["gate"], g["passed"], g["hardware_verified"]), ("build", True, False)); self.assertIn("source", g)

class Visuals(Course):
    """The gate wants the browser's check for exactly the visuals that are there. The browser is replaced by a program that finds what the file says."""
    BLOCK = "\n```visual\nfile: order.svg\ncaption: Order\ntext: Two comes before one.\n```\n"; NAME = "the visuals passed in a browser, as they are now"
    def setUp(self):
        super().setUp(); python = self.dir / "browser/bin/python"; self.env["COURSE_BROWSER"] = str(self.dir / "browser")
        write(self.dir, {"browser/bin/python": "#!/usr/bin/env python3\nimport json, sys\nbad = 'broken' in open(sys.argv[3]).read()\nprint(json.dumps({'problems': ['script error: x'] if bad else [], 'notes': [], 'shots': []}))\n"}); python.chmod(0o755)
        lesson = self.tree / f"content/m{NN}/01-idea.md"; lesson.write_text(lesson.read_text() + self.BLOCK); self.draw("two one")
    def draw(self, text): write(self.tree, {f"content/m{NN}/visuals/order.svg": f"<svg><text>{text}</text></svg>\n"})
    def look(self, code=0): return self.script("visuals.py", "check", NN, code=code)
    def test_a_module_with_checked_visuals_is_ready(self):
        self.script("visuals.py", "made", NN, "order.svg", "a model"); self.look(); self.assertEqual(self.json(f"qa/visuals/m{NN}.json")["made"], {"order.svg": "a model"}); self.ready(); open_, g = self.gate(0); self.assertEqual(open_, {"wired checks done": "deferred"}); self.assertIn(self.NAME, [c["check"] for c in g["checks"]])
    def test_a_module_without_visuals_needs_no_check(self):
        self.edit(f"content/m{NN}/01-idea.md", self.BLOCK, ""); shutil.rmtree(self.tree / f"content/m{NN}/visuals"); self.ready(); self.assertNotIn(self.NAME, [c["check"] for c in self.gate(0)[1]["checks"]])
    def test_a_visual_that_changed_after_its_check_is_refused_and_the_students_stay_current(self):
        self.look(); self.ready(); self.draw("one two"); self.report(); self.commit(); open_, g = self.gate(2); self.assertEqual(open_, {self.NAME: "stale", "wired checks done": "deferred"}); self.assertIn("order.svg", next(c["detail"] for c in g["checks"] if c["check"] == self.NAME))
        self.commit("gate"); self.assertIn("not merged", self.pipeline("merge", NN, code=1).stderr); self.look(); self.commit("checked again"); self.assertEqual(self.gate(0)[0], {"wired checks done": "deferred"})      # nobody had to study again
        self.assertEqual(self.script("evidence.py", NN).stdout.count("current"), 3)
    def test_other_words_for_a_visual_make_the_students_stale(self):
        self.look(); self.ready(); self.edit(f"content/m{NN}/01-idea.md", "Two comes before one.", "One is late."); self.report(); self.commit(); open_ = self.gate(2)[0]; self.assertNotIn(self.NAME, open_); self.assertEqual({v for k, v in open_.items() if "student" in k or "blind" in k}, {"stale"})
    def test_no_check_a_failed_one_and_a_record_that_cannot_be_read(self):
        self.ready(); self.assertEqual(self.gate(2)[0][self.NAME], "missing"); self.draw("broken"); self.look(1); self.report(); self.commit(); self.assertEqual(self.gate(1)[0][self.NAME], "failed"); record = f"qa/visuals/m{NN}.json"
        self.draw("two one"); self.look(); self.report(); good = (self.tree / record).read_text()
        for text in ("{ half", "[1]", '{"checked": ["order.svg"], "passed": true}', '{"checked": {"order.svg": "yes"}, "passed": true}'): write(self.tree, {record: text}); self.commit(); self.assertEqual(self.gate(2)[0][self.NAME], "malformed", text)
        write(self.tree, {record: good}); self.commit(); self.gate(0)
    def test_a_visual_without_a_place_or_a_file_is_refused(self):
        self.look(); write(self.tree, {f"content/m{NN}/visuals/extra.svg": "<svg/>"}); self.look(1); self.script("gate.py", NN, code=1); checks = {c["check"]: c for c in self.json(f"qa/gates/m{NN}.json")["checks"]}; self.assertIn("extra.svg stands in no lesson", checks[self.NAME]["detail"])
        shutil.rmtree(self.tree / f"content/m{NN}/visuals"); self.script("gate.py", NN, code=1); self.assertIn("missing: ", {c["check"]: c for c in self.json(f"qa/gates/m{NN}.json")["checks"]}[self.NAME]["detail"])
    def test_without_a_browser_there_is_no_verdict(self): (self.dir / "browser/bin/python").unlink(); self.assertIn("no verdict", self.look(2).stderr); self.assertFalse((self.tree / f"qa/visuals/m{NN}.json").exists())

class Wired(Course):
    """Missing wires hold back the claim, not the release. A failure holds back both."""
    def by_id(self): return {i["id"]: i for i in self.json(f"qa/wired/m{NN}.json")["checks"]}
    def test_waiting_is_not_passed(self):
        self.ready(); open_, g = self.gate(0); c = next(c for c in g["checks"] if c["state"] == "deferred")
        self.assertEqual((g["passed"], g["hardware_verified"], c["ok"]), (True, False, False)); self.assertIn("90-W01, 90-W02", c["detail"]); self.assertIn("NOT verified", self.wired("claim", NN, code=1).stdout)
        r = self.json(f"qa/bench/m{NN}.json"); self.assertEqual((r["verdict"], len(r["not_checked"])), ("wired checks deferred", 2))
    def test_promises_must_be_entered(self):
        self.ready(); self.edit(f"content/m{NN}/tutorial.md", "# Tutorial", "# Tutorial\n\n> **On the bench:** Press the button."); self.commit(); self.assertEqual(self.gate(2)[0]["every promise about the real Pi is in the register"], "missing")
        self.assertIn("1 promises", self.wired("list", NN).stdout); self.wired("scan", NN, "--write"); self.assertEqual(len(self.by_id()), 3)
    def test_a_wired_bench_ends_the_waiting(self):
        self.ready(); self.wired("sort", NN, "90-W01", "leds"); self.wired("sort", NN, "90-W02", "hands"); self.commit(); self.gate(0)
        self.wiring("2027-01-02", False); open_, g = self.gate(2); self.assertEqual(open_["wired checks done"], "missing"); self.assertIn("90-W01", next(c["detail"] for c in g["checks"] if c["check"] == "wired checks done"))
    def test_unknown_wiring_is_not_missing_wiring(self): self.ready(); (self.work / "bench.json").unlink(); self.assertEqual(self.gate(2)[0]["wired checks done"], "missing")
    def test_nothing_passes_without_wires(self): self.ready(); self.assertIn("NEEDS MIKE", self.wired("result", NN, "90-W01", "passed", "--by", "course-checker", "--evidence", "x", code=1).stderr); self.assertEqual(self.by_id()["90-W01"]["status"], "waiting")
    def test_a_known_failure_blocks_although_nothing_is_wired(self):
        self.ready(); self.wired("result", NN, "90-W01", "failed", "--by", "course-checker", "--evidence", "stays dark"); self.commit(); open_, g = self.gate(1); self.assertEqual(open_["no known failure on the hardware"], "failed"); self.assertFalse(g["passed"])
        self.report(); self.assertEqual(self.json(f"qa/bench/m{NN}.json")["verdict"], "failed"); self.assertIn("--resolved", self.report(code=1).stderr); self.commit()
        self.assertIn("not merged", self.pipeline("merge", NN, code=1).all); self.assertEqual(self.git("rev-parse", "main"), self.git("rev-parse", "main", at=self.origin))
        # rewriting it as missing wiring, or losing it, does not help
        d = self.json(f"qa/wired/m{NN}.json"); d["checks"][0]["status"] = "waiting"; self.put(f"qa/wired/m{NN}.json", d); self.commit(); self.assertEqual(self.gate(1)[0]["register of wired checks is valid"], "failed")
        d["checks"].pop(0); self.put(f"qa/wired/m{NN}.json", d); self.commit(); self.assertEqual(self.gate(1)[0]["register of wired checks is valid"], "failed")
    def test_withdrawing(self):
        self.ready(); who = ("--by", "course-checker", "--evidence", "x"); self.assertIn("still promises", self.wired("withdraw", NN, "90-W02", *who, code=1).stderr); self.edit(f"content/m{NN}/lab.md", "## On the bench", "## Later"); self.wired("withdraw", NN, "90-W02", *who)
        self.edit(f"content/m{NN}/01-idea.md", "Expected on the Pi: the", "The"); self.wired("result", NN, "90-W01", "failed", *who); self.assertIn("only Mike", self.wired("withdraw", NN, "90-W01", *who, code=1).stderr)
    def test_the_writer_cannot_sign(self):
        self.ready()
        for c in (("result", NN, "90-W01", "failed", "--evidence", "x"), ("report", NN)): self.assertIn("the writer cannot sign", self.wired(*c, "--by", "course-writer", code=1).stderr)
        r = self.json(f"qa/bench/m{NN}.json"); r["by"] = "course-writer"; self.put(f"qa/bench/m{NN}.json", r); self.commit(); self.assertEqual(self.gate(1)[0]["bench verdict by a checker"], "failed")
    def test_a_verdict_cannot_say_more_than_the_records(self): self.ready(); r = self.json(f"qa/bench/m{NN}.json"); r["verdict"] = "passed"; self.put(f"qa/bench/m{NN}.json", r); self.commit(); self.assertEqual(self.gate(1)[0]["bench verdict by a checker"], "failed")
    def test_verified_only_after_every_check_and_only_for_this_version(self):
        self.ready(); self.wiring("2027-01-02", "2027-01-02")
        for i in ("90-W01", "90-W02"): self.wired("result", NN, i, "passed", "--by", "course-checker", "--evidence", "seen")
        self.report(); self.commit(); open_, g = self.gate(0); self.assertEqual((open_, g["hardware_verified"]), ({}, True)); self.commit("gate"); self.assertIn("verified on hardware", self.wired("claim", NN).stdout)
        self.assertIn("m01", self.wired("claim", code=1).stdout)                                # one module is not the course
        self.edit(f"content/m{NN}/01-idea.md", "better", "new"); self.commit(); self.wired("claim", NN, code=1); self.wiring(False, False); self.students(); self.report(); self.commit()
        self.assertEqual(self.gate(0)[0], {"wired checks done": "deferred"})                    # passed for an old version and the wires are gone: it waits again
    def verified(self):
        self.ready(); self.wiring(True, True); self.wired("sort", NN, "90-W01", "leds")
        for i in ("90-W01", "90-W02"): self.wired("result", NN, i, "passed", "--by", "course-checker", "--evidence", "seen")
        self.report(); self.commit(); self.assertTrue(self.gate(0)[1]["hardware_verified"]); self.commit("gate")
    def test_a_changed_question_opens_the_check_again(self):
        self.verified(); self.wiring(True, False); self.assertIn("no longer counts", self.wired("sort", NN, "90-W01", "sensor").stdout); self.commit(); self.wired("claim", NN, code=1); self.assertIn("90-W01 again", self.wired("list", NN).stdout)
        self.report(); self.commit(); open_, g = self.gate(0); self.assertEqual((open_, g["hardware_verified"]), ({"wired checks done": "deferred"}, False))      # it waits like any other
        self.wired("sort", NN, "90-W01", "leds"); self.report(); self.commit(); self.assertTrue(self.gate(0)[1]["hardware_verified"])                      # the question that was answered is back
        d = self.json(f"qa/wired/m{NN}.json"); d["checks"][0]["what"] = "the blue LED"; self.put(f"qa/wired/m{NN}.json", d); self.commit(); self.wired("claim", NN, code=1); del d["checks"][1]["asked"]; self.put(f"qa/wired/m{NN}.json", d); self.assertIn("90-W02 again", self.wired("list", NN).stdout)
        self.wired("result", NN, "90-W01", "failed", "--by", "course-checker", "--evidence", "dark"); self.wired("sort", NN, "90-W01", "sensor"); self.assertEqual(self.by_id()["90-W01"]["status"], "failed"); self.commit(); self.gate(1)
    def test_status_asks_the_records_again(self):
        write(self.dir, {"bin/hermes": "#!/bin/sh\necho '[]'\n"}); (self.dir / "bin/hermes").chmod(0o755); self.verified(); says = lambda: self.pipeline("status").stdout
        self.git("merge", "-q", "--ff-only", f"course/m{NN}"); self.assertIn("software ready and merged, hardware verified", says())
        def then(expected): self.commit(); self.git("merge", "-q", "--ff-only", f"course/m{NN}"); self.assertNotIn(", hardware verified", says()); self.assertIn(expected, says())
        self.wired("add", NN, "more", "sensor"); then("hardware NOT verified (1 not checked yet)"); self.wired("result", NN, "90-W01", "failed", "--by", "course-checker", "--evidence", "dark"); then("(1 FAILED, 1 not checked yet)")
        self.edit(f"content/m{NN}/01-idea.md", "better", "new"); then("changed since its gate: gate it again, hardware NOT verified (1 FAILED, 1 to check again, 1 not checked yet)")
    def test_only_mike_can_have_waived(self):
        self.ready(); f = f"qa/bench/m{NN}-tests.json"; t = self.json(f); del t["runs"]["plain"]; self.put(f, t); r = self.json(f"qa/bench/m{NN}.json"); r.update(verdict="waived by Mike", waiver="go"); self.put(f"qa/bench/m{NN}.json", r); self.commit(); open_ = self.gate(1)[0]
        self.assertEqual((open_["ordinary tests passed on the bench Pi"], open_["bench verdict by a checker"]), ("missing", "failed")); r["by"] = "Mike"; self.put(f"qa/bench/m{NN}.json", r); self.commit(); self.gate(0)
    def test_mikes_waiver_releases_but_proves_nothing(self):
        self.ready(); (self.tree / f"qa/bench/m{NN}-tests.json").unlink(); self.assertIn("only Mike", self.report("--waive", "go", code=1).stderr); self.wired("report", NN, "--by", "Mike", "--waive", "the bench is away"); self.commit()
        self.assertFalse(self.gate(0)[1]["hardware_verified"]); self.wired("claim", NN, code=1); self.wired("result", NN, "90-W01", "failed", "--by", "course-checker", "--evidence", "dark"); self.commit(); self.gate(1)   # but not for a failure

class Block(Course):
    """The hardware block in STATUS.md says what the records say, and nothing else goes out."""
    def says(self, at=None): t = ((at or self.tree) / "STATUS.md").read_text(); self.assertEqual((t.count(BEGIN), t.count(END)), (1, 1)); return t[t.index(BEGIN):t.index(END) + len(END)]
    def result(self, id_, outcome="passed"): self.wired("result", NN, id_, outcome, "--by", "course-checker", "--evidence", "seen")
    def all_passed(self): self.ready(); self.wiring(True, True); self.result("90-W01"); self.result("90-W02"); self.report()
    def module_01(self):
        """Module 01 promises nothing about the real Pi: its ordinary tests and a verdict are enough. The invented check.sh wants a lab."""
        write(self.tree, {"code/m01-start/lab/solution/lab.hpp": "// works\n"}); self.script("bench.py", "test", "01"); self.wired("report", "01", "--by", "course-checker")
    def test_waiting_checks(self):
        self.assertEqual(self.says(), block("NOT verified. no record yet")); self.ready(); self.assertEqual(self.says(), block("NOT verified. wired checks: 2 waiting")); self.assertEqual(self.git("status", "--porcelain", at=self.tree), "")
        self.wiring(True, True); self.assertIn("is what the records say", self.wired("block", "--check", "HEAD").stdout); self.wiring(False, False)      # what is wired today is not in the commit, so it is not in the block
        self.edit(f"content/m{NN}/tutorial.md", "# Tutorial", "# Tutorial\n\n> **On the bench:** Press the button."); self.wired("block", "--write"); self.assertEqual(self.says(), block("NOT verified. wired checks: 2 waiting, 1 not in the register yet; bench verdict: out of date"))
        self.wired("scan", NN, "--write"); self.assertEqual(self.says(), block("NOT verified. wired checks: 3 waiting; bench verdict: out of date"))
    def test_a_failed_check(self):
        self.all_passed(); self.result("90-W01", "failed"); self.assertIn("wired checks: 1 failed", self.says()); self.report(); self.assertEqual(self.says(), block("NOT verified. wired checks: 1 failed; bench verdict: failed"))
    def test_failed_ordinary_tests(self):
        self.all_passed(); self.edit(f"{CODE}/lab/solution/lab.hpp", "works", "fails"); self.bench(code=1); self.assertIn("ordinary tests on the bench Pi: failed", self.says()); self.assertIn("2 out of date", self.says())
    def test_stale_records(self):
        self.all_passed(); self.commit(); old = self.says(); self.assertIn(f"| {NN} | verified |", old); self.edit(f"content/m{NN}/lab-review.md", "Walk", "Long walk"); self.commit(); self.assertEqual(self.says(), old)
        self.assertIn("is not what the records say", self.wired("block", "--check", "HEAD", code=1).stdout); self.assertIn("is not what the records say", self.pipeline("preflight", NN, code=1).stderr)      # nobody renewed it, and it is refused
        self.wired("block", "--write"); self.assertEqual(self.says(), block("NOT verified. wired checks: 2 out of date; bench verdict: out of date"))
        self.edit(f"{CODE}/lab/solution/lab.hpp", "works", "works better"); self.wired("block", "--write"); self.assertIn("ordinary tests on the bench Pi: out of date", self.says())
    def test_verified_only_when_everything_has_passed(self):
        self.all_passed(); self.assertEqual(self.says(), block("verified", good=1))                                                        # one module is not the course
        self.module_01(); self.assertEqual(self.says(), block("verified", "verified", "verified", 2)); self.commit(); self.wired("claim"); self.assertEqual(self.gate(0)[0], {}); self.commit("gate")
        self.pipeline("merge", NN); self.assertEqual(self.says(self.main), block("verified", "verified", "verified", 2)); self.assertEqual(self.do("git", "show", "main:STATUS.md", at=self.origin).stdout, (self.main / "STATUS.md").read_text())
    def test_every_record_is_required(self):
        """From a fully verified course, one record at a time is lost, damaged, waived or signed by the wrong person."""
        self.all_passed(); self.module_01(); self.commit(); names = [f"qa/bench/m{NN}.json", f"qa/bench/m{NN}-tests.json", f"qa/wired/m{NN}.json", "qa/bench/m01.json", "qa/bench/m01-tests.json"]
        def now(): self.wired("block", "--write"); return self.says()
        for name in names:
            f = self.tree / name; good = f.read_bytes()
            for data in (None, b'{"note": "\xff", ' + good[1:], good[:-9], b"{}"):
                with self.subTest(name, data=data and data[:12]): f.unlink() if data is None else f.write_bytes(data); self.assertIn("**Hardware: NOT verified.**", now()); self.assertIn("1 of 2 modules", self.says()); f.write_bytes(good)
        self.assertIn("**Hardware: verified.**", now()); v = self.json(names[0])
        for change in ({"by": "course-writer"}, {"verdict": "failed"}, {"verdict": "waived by Mike", "by": "Mike", "waiver": "go"}, {"source": "sha256:other"}):
            with self.subTest(change): self.put(names[0], {**v, **change}); self.assertIn("**Hardware: NOT verified.**", now())
    def test_the_text_around_it_is_not_touched(self):
        f = self.tree / "STATUS.md"; f.write_bytes(b"\xff before\r\n\n" + block("verified").encode() + b"\r\nafter, no line end"); self.wired("block", "--write"); self.assertEqual(f.read_bytes(), b"\xff before\r\n\n" + block("NOT verified. no record yet").encode() + b"\r\nafter, no line end")
        f.write_text("# Status\n"); self.wired("block", "--write"); self.assertEqual(f.read_text(), f"# Status\n\n{block('NOT verified. no record yet')}\n")
        for broken in (STATUS + BEGIN, STATUS + STATUS, STATUS.replace(END, ""), STATUS.replace(BEGIN, ""), f"{END}\n{BEGIN}\n"):
            f.write_text(broken); self.assertIn("exactly once", self.wired("block", "--write", code=1).stderr); self.assertEqual(f.read_text(), broken); self.assertIn("exactly once", self.wired("block", "--check", code=1).stdout)
    def refuse(self, texts, *words):
        """preflight, merge and docs refuse each STATUS.md, and nothing reaches the push. The untouched one at the end shows that a push would have been seen."""
        self.ready(); Evidence.broken_git(self, '" $* " == *" push "*', f'echo "$*" >> {self.dir}/sent; echo refused >&2; exit 1'); sent = self.dir / "sent"; right = {at: (at / "STATUS.md").read_bytes() for at in (self.tree, self.main)}
        for change in texts:
            with self.subTest(change):
                for at, data in right.items(): (at / "STATUS.md").write_bytes(change(data)); self.assertNotEqual(change(data), data)
                self.commit("by hand"); before = self.git("for-each-ref")
                for r in (self.pipeline("preflight", NN, code=1), self.pipeline("merge", NN, code=1), self.pipeline("docs", "x", "STATUS.md", code=1)): self.assertRegex(r.stderr, "|".join(words)); self.assertNotIn("Traceback", r.all)
                self.assertFalse(sent.exists()); self.assertEqual(self.git("for-each-ref"), before); self.assertFalse((self.tree / f"qa/gates/m{NN}.json").exists()); self.git("checkout", "-q", "STATUS.md")
        (self.tree / "STATUS.md").write_bytes(right[self.tree]); self.commit("as it was"); self.assertIn("NOT PUBLISHED", self.pipeline("merge", NN, code=1).stderr); self.news(); self.assertIn("NOT PUBLISHED", self.pipeline("docs", "x", "STATUS.md", code=1).stderr); self.assertEqual(sent.read_text().count("\n"), 2)
    def test_a_block_edited_by_hand_is_refused(self):
        row = f"| {NN} | ".encode()
        self.refuse([lambda d: d.replace(b"NOT verified.**", b"verified.**"), lambda d: re.sub(re.escape(row) + rb".*", row + b"verified |", d), lambda d: d.replace(b"NOT verified", b"verified"), lambda d: d.replace(b"0 of 2", b"2 of 2"), lambda d: d.replace(b"|---|---|", b"|---|---|\n| 02 | verified |"),
                     lambda d: d.replace(b"**Hardware", b"\xff**Hardware"), lambda d: d.replace(b"\n", b"\r\n")], "is not what the records say")
    def test_a_missing_or_second_block_is_refused(self):
        self.refuse([lambda d: b"# Status\n", lambda d: d + d, lambda d: d.replace(END.encode(), b""), lambda d: d.replace(BEGIN.encode(), BEGIN.encode().replace(b"begin", b"start"))], "has no hardware block", "exactly once")
    def test_docs_looks_again_at_what_it_has_committed(self):
        """STATUS.md changes between the first look and the commit."""
        self.news(); old = self.git("rev-parse", "main"); f = self.main / "STATUS.md"
        Evidence.broken_git(self, '" $* " == *" commit "*', f"sed -i 's/NOT verified/verified/' {f}"); r = self.pipeline("docs", "x", "STATUS.md", code=1); self.assertIn("is not what the records say", r.stderr); self.assertIn("Nothing was sent", r.stderr); self.assertEqual((self.git("rev-parse", "main"), self.git("rev-parse", "main", at=self.origin)), (old, old))
    def test_records_that_git_ignores_do_not_count(self):
        """The block says verified, and so do the records in the folder. But one of them is not in the commit."""
        self.all_passed(); self.module_01(); name = "qa/bench/m01.json"; (self.main / ".git/info/exclude").write_text(name + "\n"); self.commit(); self.assertEqual(self.git("status", "--porcelain", at=self.tree), "")
        self.assertIn(f"not in the commit: {name}", self.pipeline("preflight", NN, code=1).stderr); (self.tree / name).unlink(); self.assertIn("is not what the records say", self.pipeline("preflight", NN, code=1).stderr)
    def test_the_words_around_it_are_not_judged(self):
        self.ready(); self.edit("STATUS.md", "More text.", "We tested every lab on the wired bench."); self.commit(); self.assertIn("Hardware NOT verified", self.pipeline("merge", NN).stdout); self.assertEqual(self.says(self.main), block("NOT verified. wired checks: 2 waiting"))

class Bench(Course):
    """Ordinary tests run without wires. Pins stay alone, and a broken connection is not a broken module."""
    def calls(self): return (self.home / "calls").read_text()
    def test_only_pretend_hardware_and_builds_beside_the_code(self):
        self.bench(); runs = [c for c in self.calls().splitlines() if "check.sh" in c]; self.assertEqual(len(runs), 2); self.assertTrue(all("NK_SIM=1" in c and "BUILD_ROOT=$HOME/course-bench/build/90-" in c for c in runs))
        self.assertEqual(self.json(f"qa/bench/m{NN}-tests.json")["revision"], self.git("rev-parse", "HEAD", at=self.tree)); self.assertFalse((self.home / "course-bench/code/build").exists())
    def test_a_real_failure(self):
        self.ready(); self.edit(f"{CODE}/lab/solution/lab.hpp", "works", "fails"); self.bench(code=1); self.report(); self.commit(); open_ = self.gate(1)[0]
        self.assertEqual((open_["ordinary tests passed on the bench Pi"], open_["bench verdict by a checker"]), ("failed", "failed"))
    def test_a_broken_connection_keeps_the_old_result(self):
        self.ready(); old = self.json(f"qa/bench/m{NN}-tests.json")
        for how in ("breaks", "down"): (self.home / how).touch(); r = self.bench(code=None); self.assertNotEqual(r.returncode, 0); self.assertNotIn("FAILED", r.stdout); self.assertEqual(self.json(f"qa/bench/m{NN}-tests.json"), old)
    def test_a_missing_tool_is_no_failure(self):
        (self.home / "no-valgrind").write_text(NO_VALGRIND); self.bench(code=2); r = self.json(f"qa/bench/m{NN}-tests.json")["runs"]; self.assertEqual((r["plain"]["state"], r["memory checkers"]["state"], r["memory checkers"]["tool_missing"]), ("passed", "no verdict", True))
    def test_a_checker_that_cannot_start_is_known_by_its_words_not_its_lines(self):
        """In the bench's record and in the build gate on the studio Pi."""
        for texts, state, code in ((NO_CHECKER, "no verdict", 2), (REAL_FAILURE, "failed", 1)):
            for name, text in texts.items():
                with self.subTest(name):
                    (self.home / "no-valgrind").write_text(text); f = self.tree / f"qa/bench/m{NN}-tests.json"; f.unlink(missing_ok=True)      # a failure of the case before would stay in the record
                    self.bench(code=None); r = self.json(f)["runs"]["memory checkers"]; self.assertEqual((r["state"], r.get("tool_missing", False)), (state, code == 2))
                    self.script("gate.py", NN, code=None, HOME=str(self.home)); self.assertEqual({c["check"]: c["state"] for c in self.json(f"qa/gates/m{NN}.json")["checks"]}["solution under the memory checkers"], state)
    def test_each_run_must_have_left_a_result(self):
        self.ready(); f = f"qa/bench/m{NN}-tests.json"; good = self.json(f)
        for name in ("plain", "memory checkers"): t = json.loads(json.dumps(good)); del t["runs"][name]; self.put(f, t); self.commit(); self.assertEqual(self.gate(2)[0]["ordinary tests passed on the bench Pi"], "missing")
        for excuse, code in (({"state": "no verdict"}, 2), ({"state": "no verdict", "tool_missing": "yes"}, 2), ({"state": "", "tool_missing": True}, 2), ({"state": "no verdict", "tool_missing": True}, 0)): t = {**good, "runs": {**good["runs"], "memory checkers": excuse}}; self.put(f, t); self.report(code=None); self.commit(); self.gate(code)
    def test_a_failure_survives_whatever_comes_after_it(self):
        self.edit("code/check.sh", "if grep -q", 'if [ -e "$HOME/memory-fails" ] && [ "${SAN:-0}" = 1 ]; then echo leak; exit 6; fi\nif grep -q'); self.commit(); self.ready(); f = f"qa/bench/m{NN}-tests.json"; good = self.json(f)
        (self.home / "no-model").touch(); r = self.bench(code=2); self.assertIn("nobody knows which board", r.stdout); self.assertEqual(self.json(f), good); self.gate(0); self.commit("gate")      # passed, but where?
        (self.home / "memory-fails").touch(); self.assertIn("reading the board", self.bench(code=1).stdout); t = self.json(f); self.assertEqual((t["board"], t["runs"]["memory checkers"]["state"], t["runs"]["plain"]["state"]), ("unknown", "failed", "passed"))
        self.commit(); self.assertEqual(self.gate(1)[0]["ordinary tests passed on the bench Pi"], "failed")
        for name in ("no-model", "memory-fails"): (self.home / name).unlink()
        (self.home / "no-valgrind").write_text(NO_VALGRIND); self.bench(code=2); self.assertEqual(self.json(f)["runs"]["memory checkers"]["state"], "failed")      # a tool that is gone now does not undo it
        (self.home / "no-valgrind").unlink(); self.bench(); self.assertEqual(self.json(f)["runs"]["memory checkers"]["state"], "passed")            # a run that passes does
    def test_a_failure_is_kept_before_the_next_run_starts(self):
        self.ready(); self.edit("code/check.sh", "if grep -q", 'if [ -e "$HOME/plain-fails" ]; then [ "${SAN:-0}" = 1 ] && { cp "$HOME/../course-work/m90/qa/bench/m90-tests.json" "$HOME/seen"; } || { echo broken; exit 6; }; fi\nif grep -q'); (self.home / "plain-fails").touch(); self.bench(code=1)
        self.assertEqual({k: r["state"] for k, r in json.loads((self.home / "seen").read_text())["runs"].items()}, {"plain": "failed"})
    def test_another_board_does_not_count(self): self.ready(); (self.home / "model").write_text("Some PC"); self.bench(); self.commit(); self.assertEqual(self.gate(2)[0]["ordinary tests passed on the bench Pi"], "no verdict")
    def test_pins_are_left_alone_while_nothing_is_wired(self):
        for c in (("run", NN, "blink"), ("i2c",), ("reboot",)): self.assertIn("NEEDS MIKE", self.script("bench.py", *c, code=1).stderr)
        self.assertEqual(self.calls(), "")
    def test_the_first_baseline_is_never_overwritten(self): old = (self.main / BASELINE).read_bytes(); self.script("bench.py", "baseline", at=self.main, code=None); self.assertEqual((self.main / BASELINE).read_bytes(), old); self.assertEqual(len(list((self.work / "baselines").iterdir())), 1)

class Release(Course):
    """Blockers appear before anything changes, and only a push that the server confirms is called one."""
    def state(self): return self.git("for-each-ref"), self.git("status", "--porcelain", "-uall"), self.git("for-each-ref", at=self.origin, code=None), self.git("status", "--porcelain", "-uall", at=self.tree), self.git("worktree", "list")
    def blocked(self, *words):
        """preflight and merge both name the blocker, and nothing changes: not even the gate runs."""
        before = self.state()
        for c in ("preflight", "merge"):
            r = self.pipeline(c, NN, code=1)
            for w in words: self.assertIn(w, r.all)
            self.assertNotIn("merged and pushed", r.all)
        self.assertEqual(self.state(), before)
    def test_a_release_with_waiting_checks(self):
        self.ready(); base = (self.main / BASELINE).read_bytes(); self.assertIn("nothing in the way", self.pipeline("preflight", NN).stdout); r = self.pipeline("merge", NN); self.assertIn("merged and pushed", r.stdout); self.assertIn("Hardware NOT verified", r.stdout)
        tip = self.git("rev-parse", "main"); self.assertEqual(tip, self.git("rev-parse", "main", at=self.origin)); self.assertIn("Not checked on hardware", self.git("log", "-1", "--format=%B")); self.assertIn("better", (self.main / f"content/m{NN}/01-idea.md").read_text())
        self.assertEqual((self.main / BASELINE).read_bytes(), base); self.assertEqual(self.git("status", "--porcelain", "-uall"), f"?? {BASELINE}"); self.assertEqual(self.git("ls-files", BASELINE), "")
        self.assertFalse(self.tree.exists()); self.assertEqual(self.git("worktree", "list").count("\n"), 0); self.assertFalse(list((self.work / "tmp").glob("*release-*"))); self.assertEqual(self.json(f"qa/wired/m{NN}.json", at=self.main)["checks"][0]["status"], "waiting")
    def test_a_card_in_the_background_goes_as_far_as_the_push(self):
        self.ready(); main = self.git("rev-parse", "main"); Evidence.broken_git(self, '" $* " == *" push "*', f"echo sent >> {self.dir}/sent"); r = self.pipeline("merge", NN, "--no-push"); self.assertIn("ready to publish, and NOT published", r.stdout); self.assertNotIn("merged and pushed", r.all)
        self.assertFalse((self.dir / "sent").exists()); self.assertEqual((self.git("rev-parse", "main"), self.git("rev-parse", "main", at=self.origin)), (main, main)); self.assertTrue(self.tree.exists()); self.assertFalse(list((self.work / "tmp").glob("*release-*")))
        command = r.stdout.splitlines()[-1].split("  ", 1)[1]; write(self.work, {"settings.sh": "true\n"}); self.assertTrue(command.endswith(f"pipeline.py merge {NN}")); self.assertIn("merged and pushed", self.do("bash", "-c", command, at=self.dir).stdout); self.assertEqual((self.dir / "sent").read_text(), "sent\n")
    def test_a_card_in_the_background_is_held_by_the_same_checks(self): self.ready(); self.edit(f"content/m{NN}/01-idea.md", "better", "new"); self.wired("block", "--write"); self.commit(); self.assertNotIn("ready to publish", self.pipeline("merge", NN, "--no-push", code=1).all)
    def test_only_the_approved_origin(self):
        self.ready(); bad = str(self.dir / "other.git"); self.git("init", "-q", "--bare", bad)
        self.git("remote", "set-url", "--push", "origin", bad); self.blocked("origin pushes to", bad); self.git("config", "--unset", "remote.origin.pushurl")
        self.git("remote", "set-url", "--add", "origin", bad); self.blocked("origin fetches from"); self.git("remote", "set-url", "--delete", "origin", bad)
        self.git("config", f"url.{bad}.insteadOf", str(self.origin)); self.blocked("approved is only"); self.assertEqual(self.git("for-each-ref", at=bad), "")
    def test_the_real_address(self): self.assertIn(f'\nAPPROVED = "{APPROVED}"', (SCRIPTS / "pipeline.py").read_text())
    def test_main_must_be_clean_except_for_the_baseline(self):
        self.ready(); write(self.main, {"qa/bench/other.json": "{}", "STATUS.md": "half a sentence"}); self.blocked("qa/bench/other.json", "STATUS.md"); (self.main / "qa/bench/other.json").unlink(); self.git("checkout", "STATUS.md")
        self.git("add", BASELINE); self.blocked(BASELINE); self.git("reset", "-q"); self.git("switch", "-qc", "elsewhere"); self.blocked("not on the branch main")
    def test_main_and_origin_must_agree(self):
        self.ready(); self.git("commit", "-q", "--allow-empty", "-m", "never pushed"); self.blocked("origin/main is"); self.git("reset", "-q", "--hard", "HEAD~1"); (self.origin / "HEAD").unlink(); self.blocked("origin does not answer")
    def test_the_branch_must_contain_main(self): self.ready(); self.edit("STATUS.md", "Status", "News", at=self.main); self.git("commit", "-qm", "news", "STATUS.md"); self.git("push", "-q", "origin", "main"); self.blocked("does not contain the current main")
    def test_the_branch_must_not_bring_a_baseline(self): self.ready(); write(self.tree, {BASELINE: "{}"}); self.commit(); self.blocked("not part of a release")
    def test_loose_files_are_named_and_never_swept_in(self): self.ready(); write(self.tree, {"qa/private-notes.txt": "x"}); self.blocked("qa/private-notes.txt")
    def test_stale_evidence_stops_the_release(self):
        self.ready(); self.edit(f"content/m{NN}/01-idea.md", "better", "new"); self.wired("block", "--write"); self.commit(); main = self.git("rev-parse", "main"); r = self.pipeline("merge", NN, code=1); self.assertIn("not merged: evidence is missing, out of date", r.stderr); self.assertEqual((self.git("rev-parse", "main"), self.git("rev-parse", "main", at=self.origin)), (main, main))
    def failed_release(self, *words):
        main = self.git("rev-parse", "main"); r = self.pipeline("merge", NN, code=1); self.assertNotIn("merged and pushed", r.all); [self.assertIn(w, r.all) for w in words]
        self.assertEqual(self.git("rev-parse", "main"), main); self.assertTrue(self.tree.exists()); self.assertEqual(self.git("worktree", "list").count("\n"), 1); return main
    def test_a_refused_push_is_no_publication(self):
        self.ready(); write(self.origin, {"hooks/pre-receive": "#!/bin/sh\necho no; exit 1\n"}); (self.origin / "hooks/pre-receive").chmod(0o755); main = self.failed_release("NOT PUBLISHED"); self.assertEqual(self.git("rev-parse", "main", at=self.origin), main)
        (self.origin / "hooks/pre-receive").unlink(); self.assertIn("merged and pushed", self.pipeline("merge", NN).stdout)      # and the next try works
    def test_a_push_that_goes_nowhere_is_not_believed(self):
        self.ready(); real = shutil.which("git"); write(self.dir, {"bin/git": f'#!/bin/bash\n[[ " $* " == *" push "* ]] && exit 0\nexec {real} "$@"\n'}); (self.dir / "bin/git").chmod(0o755); self.failed_release("NOT CONFIRMED")
    def shim(self, when, do): Evidence.broken_git(self, when, do)
    def sent(self): f = self.dir / "sent"; return f.read_text() if f.exists() else ""
    def on_site_build(self, code): p = self.tree / "site/build.py"; p.write_text(p.read_text() + f"\nimport subprocess\n{code}\n"); self.commit("the build of the website does more")
    def test_a_target_that_changes_during_the_release_gets_nothing(self):
        self.ready(); bad = str(self.dir / "other.git"); self.git("init", "-q", "--bare", bad); before = self.git("rev-parse", "main")
        flag = self.dir / "drift"; cfg = self.dir / "drift.json"; self.on_site_build(f"import json, os\nif os.path.exists({str(flag)!r}): subprocess.run(['git', '-C', {str(self.main)!r}, 'config', *json.load(open({str(cfg)!r}))], check=True)"); flag.touch()
        self.shim('" $* " == *" push "*', f"echo \"$*\" >> {self.dir}/sent")
        for change, undo in ((["remote.origin.pushurl", bad], ["--unset", "remote.origin.pushurl"]), ([f"url.{bad}.insteadOf", str(self.origin)], ["--unset", f"url.{bad}.insteadOf"]), ([f"url.{bad}.pushInsteadOf", str(self.origin)], ["--unset", f"url.{bad}.pushInsteadOf"]), (["remote.origin.url", bad], ["remote.origin.url", str(self.origin)])):
            cfg.write_text(json.dumps(change)); self.assertIn("nothing in the way", self.pipeline("preflight", NN).stdout); r = self.pipeline("merge", NN, code=1); self.assertIn("Nothing was sent", r.stderr); self.assertEqual(self.sent(), ""); self.assertEqual(self.git("rev-parse", "main"), before); self.git("config", *undo)
        self.assertEqual(self.git("for-each-ref", at=bad), ""); flag.unlink(); self.pipeline("merge", NN); self.assertEqual(self.sent().count("\n"), 1)      # and without the change it goes out, once
    def test_a_target_that_changes_during_docs_gets_nothing(self):
        bad = str(self.dir / "other.git"); self.git("init", "-q", "--bare", bad); self.news(); old = self.git("rev-parse", "main"); real = shutil.which("git")
        self.shim('" $* " == *" commit "*', f"{real} -C {self.main} config remote.origin.pushurl {bad}"); r = self.pipeline("docs", "x", "STATUS.md", code=1); self.assertIn("Nothing was sent", r.stderr); self.assertEqual((self.git("rev-parse", "main"), self.git("for-each-ref", at=bad)), (old, "")); self.assertIn("News", (self.main / "STATUS.md").read_text())
    def test_a_target_that_changes_at_the_last_moment_is_not_used(self):
        """Between the last look and the push itself, main's origin and the user's settings point elsewhere. The commit still goes to the approved place."""
        self.ready(); bad = str(self.dir / "other.git"); self.git("init", "-q", "--bare", bad); real = shutil.which("git"); conf = self.dir / "gitconfig"; calm = conf.read_text(); self.news(); once = self.dir / "once"
        self.shim(f'" $* " == *" push "* && ! -e {once}', f"touch {once}; {real} -C {self.main} config remote.origin.pushurl {bad}; {real} -C {self.main} config remote.origin.url {bad}; {real} config --file {conf} url.{bad}.insteadOf {self.origin}")
        def calm_down(): conf.write_text(calm); self.git("config", "--unset", "remote.origin.pushurl"); self.git("config", "remote.origin.url", str(self.origin)); self.assertTrue(once.exists()); once.unlink(); self.assertEqual(self.git("for-each-ref", at=bad), ""); self.assertEqual(self.git("rev-parse", "main"), self.git("rev-parse", "main", at=self.origin))
        old = self.git("rev-parse", "main"); self.assertIn("pushed STATUS.md", self.pipeline("docs", "news", "STATUS.md").stdout); calm_down(); self.assertNotEqual(self.git("rev-parse", "main"), old)
        self.git("merge", "-q", "main", at=self.tree); self.assertIn("merged and pushed", self.pipeline("merge", NN).stdout); calm_down()
    def test_the_push_takes_over_the_login_and_nothing_else(self):
        self.ready(); real = shutil.which("git"); key = "credential.https://example.invalid.helper"; conf = self.dir / "gitconfig"
        for k, v in ((key, ""), (key, "!helper --with 'words'"), ("push.followTags", "true"), ("http.proxyAuthMethod", "basic")): self.git("config", "--file", conf, "--add", k, v)
        self.shim('" $* " == *" push "*', f'{real} -C "$2" config --list > {self.dir}/used; echo "$2" > {self.dir}/where'); self.git("tag", "-am", "x", "private-tag"); self.pipeline("merge", NN); used = (self.dir / "used").read_text().splitlines()
        self.assertEqual([l for l in used if l.startswith("credential")], [f"{key}=", f"{key}=!helper --with 'words'"]); self.assertIn("http.proxyauthmethod=basic", used); self.assertFalse([l for l in used if l.startswith(("push.", "url.", "user."))]); self.assertEqual([l for l in used if "url" in l], [f"remote.origin.url={self.origin}"])
        self.assertFalse(pathlib.Path((self.dir / "where").read_text().strip()).exists()); self.assertEqual(self.git("tag", at=self.origin), ""); self.assertEqual(self.git("rev-parse", "origin/main"), self.git("rev-parse", "main"))
    def test_a_target_that_git_cannot_name_blocks(self):
        """The right address on the screen, but git says that the question failed."""
        self.ready(); real = shutil.which("git")
        for args in ("get-url --all", "get-url --push --all"):
            self.shim(f'" $* " == *" {args} "*', f"{real} \"$@\"; echo 'config unreadable' >&2; exit 128"); self.blocked(f"{args} origin failed (128)", "config unreadable")
            self.news(); old = self.git("rev-parse", "main"); self.assertIn("failed (128)", self.pipeline("docs", "x", "STATUS.md", code=1).stderr); self.assertEqual(self.git("rev-parse", "main"), old); self.git("checkout", "-q", "STATUS.md"); (self.dir / "bin/git").unlink()
    def test_a_confirmed_commit_is_never_called_unpublished(self):
        self.ready(); real = shutil.which("git"); arrives = f'{real} "$@"; echo "the connection broke" >&2; exit 1'; main = self.git("rev-parse", "main"); self.shim('" $* " == *" push "*', arrives)
        r = self.pipeline("merge", NN, code=1); sha = self.git("rev-parse", "main", at=self.origin); self.assertNotEqual(sha, main); self.assertEqual(self.git("rev-parse", "main"), main); self.assertIn("PUBLISHED, but the release is NOT finished", r.stderr); self.assertIn(sha, r.stderr); self.assertIn("the connection broke", r.stderr)
        for w in ("NOT PUBLISHED", "NOT CONFIRMED", "merged and pushed"): self.assertNotIn(w, r.all)
        self.assertIn("bring them together", self.pipeline("merge", NN, code=1).stderr); self.assertEqual(self.git("rev-parse", "main", at=self.origin), sha)      # trying again sends nothing
        steps = [l[4:].split() for l in r.stderr.splitlines() if l.startswith("  - ")]; self.assertEqual(len(steps), 3); [self.do(*s) for s in steps]; self.assertEqual(self.git("rev-parse", "main"), sha); self.assertFalse(self.tree.exists())
        self.news(); r = self.pipeline("docs", "news", "STATUS.md", code=1); self.assertIn("PUBLISHED: STATUS.md is on origin/main", r.stderr); self.assertNotIn("NOT PUBLISHED", r.all)
        self.assertNotEqual(self.git("rev-parse", "main"), sha); self.assertEqual(self.git("rev-parse", "main"), self.git("rev-parse", "main", at=self.origin)); self.assertEqual(self.git("status", "--porcelain", "-uall"), f"?? {BASELINE}")
    def test_an_unknown_end_is_not_a_refusal(self):
        """git push fails and the server cannot be asked, whether the commit arrived or not."""
        self.ready(); real = shutil.which("git"); gone = self.dir / "gone"
        for arrives in (False, True):
            with self.subTest(arrives=arrives):
                self.shim(f'" $* " == *" push "* || -e {gone} && " $* " == *" ls-remote "*', f'touch {gone}; [[ " $* " == *" push "* ]] && {real if arrives else "false"} "$@"; echo "no route" >&2; exit 128'); r = self.failed_release("NOT CONFIRMED", "Don't try again before you know"); self.assertNotIn("NOT PUBLISHED", self.pipeline("preflight", NN, code=1).stderr); gone.unlink()
        self.git("fetch", "-q", "origin"); self.git("reset", "-q", "--hard", "origin/main"); self.news(); old = self.git("rev-parse", "main"); r = self.pipeline("docs", "news", "STATUS.md", code=1)
        self.assertIn("NOT CONFIRMED", r.stderr); self.assertEqual(self.git("rev-parse", "main"), old); self.assertIn("News", (self.main / "STATUS.md").read_text())
    def test_a_git_that_does_not_answer_blocks(self):
        self.ready()
        for at in (self.main, self.tree): self.shim(f'"$2" == "{at}" && "$3" == status', "echo 'index unreadable' >&2; exit 128"); self.blocked(f"git status failed in {at}", "index unreadable"); (self.dir / "bin/git").unlink()
    def test_only_the_checked_commit_goes_out(self):
        """Somebody commits to the branch while the release runs, at three different moments. No lesson changes, only a student's record disappears."""
        self.ready(); real = shutil.which("git"); main = self.git("rev-parse", "main"); start = self.git("rev-parse", "HEAD", at=self.tree); once = self.dir / "once"; gate = self.tree / f"qa/gates/m{NN}.json"
        drop = f"touch {once}; {real} -C {self.tree} rm -q qa/students/m{NN}-haiku.json; {real} -C {self.tree} commit -qm 'QA only'"
        for moment, when in (("before the record", f'"$3" == add && -e {gate}'), ("after the record", f'"$3" == status && -e {gate} && "$({real} -C {self.tree} log -1 --format=%s)" == *"gate passed"'), ("during the trial", '" $* " == *" worktree remove --force "*')):
            with self.subTest(moment):
                self.shim(f"! -e {once} && {when}", drop); r = self.pipeline("merge", NN, code=1); self.assertTrue(once.exists()); (self.dir / "bin/git").unlink(); once.unlink()
                self.assertRegex(r.stderr, "is not the version that the gate checked|got new commits during the release"); self.assertEqual((self.git("rev-parse", "main"), self.git("rev-parse", "main", at=self.origin)), (main, main)); self.git("reset", "-q", "--hard", start, at=self.tree); gate.unlink(missing_ok=True)
        self.pipeline("merge", NN); self.assertEqual(self.git("ls-tree", "--name-only", "HEAD", f"qa/students/m{NN}-haiku.json"), f"qa/students/m{NN}-haiku.json"); self.assertEqual(self.git("rev-parse", "HEAD^2^"), start)
    def test_a_broken_website_is_found_before_the_push(self): self.ready(); write(self.tree, {"site/broken": ""}); self.commit(); main = self.failed_release("the website fails in the merged version"); self.assertEqual(self.git("rev-parse", "main", at=self.origin), main)
    def test_a_failure_after_the_push_is_not_a_finished_release(self):
        self.ready(); (self.dir / "site-fails-on-main").touch(); r = self.pipeline("merge", NN, code=1); self.assertIn("NOT finished", r.stderr); self.assertNotIn("merged and pushed", r.all); self.assertEqual(self.git("rev-parse", "main"), self.git("rev-parse", "main", at=self.origin))
    def test_builds_stay_outside(self): self.assertIn("inside a git checkout", self.script("gate.py", NN, code=1, COURSE_TMP=str(self.main / "tmp")).stderr); self.assertFalse((self.main / "tmp").exists())
    def test_docs(self):
        write(self.main, {"STATUS.md": STATUS + "\nnews\n", "hermes/BACKLOG.json": "{\"items\": []}"}); self.assertIn("only STATUS.md", self.pipeline("docs", "x", "README.md", code=1).stderr); self.assertIn("uncommitted change", self.pipeline("docs", "x", "STATUS.md", code=1).stderr); self.git("checkout", "hermes/BACKLOG.json")
        write(self.origin, {"hooks/pre-receive": "#!/bin/sh\nexit 1\n"}); (self.origin / "hooks/pre-receive").chmod(0o755); old = self.git("rev-parse", "main"); self.assertIn("NOT PUBLISHED", self.pipeline("docs", "x", "STATUS.md", code=1).stderr); self.assertEqual(self.git("rev-parse", "main"), old); self.assertIn("news", (self.main / "STATUS.md").read_text())
        (self.origin / "hooks/pre-receive").unlink(); self.pipeline("docs", "news", "STATUS.md"); self.assertEqual(self.git("rev-parse", "main"), self.git("rev-parse", "main", at=self.origin)); self.assertEqual(self.git("show", "--name-only", "--format=", "HEAD"), "STATUS.md")

class Board(unittest.TestCase):
    def test_interrupted_flagged_or_failed(self):
        env = {**os.environ, "COURSE_TMP": str(TMP)}; code = "import json, sys; sys.path.insert(0, sys.argv[1]); import pipeline\nfor e in sys.argv[2:]: print(pipeline.stopped({'status': 'blocked', 'last_failure_error': e}))\n"
        with tempfile.TemporaryDirectory(dir=TMP) as d:
            f = pathlib.Path(d, "ask.py"); f.write_text(code)
            says = subprocess.run([sys.executable, "-B", str(f), str(SCRIPTS), "rate_limit: usage limit reached", "HTTP 529 overloaded", "content_policy_blocked: flagged for cybersecurity (429)", "worker exited 1", ""], capture_output=True, text=True, env=env, check=True).stdout.split("\n")
        self.assertIn("no verdict", says[0]); self.assertIn("no verdict", says[1]); self.assertIn("FLAGGED", says[2]); self.assertNotIn("tries again", says[2]); self.assertIn("failed", says[3]); self.assertEqual(says[4], "")

if __name__ == "__main__": unittest.main(verbosity=2)
