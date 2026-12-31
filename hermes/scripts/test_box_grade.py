#!/usr/bin/env python3
"""Does `box.py grade` keep the output of the hidden test and the blind student's reasons out of git, and in private files instead?
  python3 hermes/scripts/test_box_grade.py                      test the box.py next to this file
  BOX_PY=/path/to/box.py python3 hermes/scripts/test_box_grade.py    test another version of it

Runs the real pack once and the real grade for every case, on an invented course and hidden test in a new folder under $COURSE_TMP,
which it removes. It never looks at a real room, exam or record. It needs what pack and grade need: git, g++, cmake, make, the group
coursebox, and Valgrind where ASan cannot start. Elsewhere box.py never starts Valgrind, so the tests in which a stand-in for it breaks down are skipped.
Every line of the invented hidden test that can be quoted holds a marker, new in each run."""
import json, os, pathlib, shutil, stat, subprocess, sys, tempfile, unittest, uuid
import pretend_log

HERE = pathlib.Path(__file__).resolve().parent; REPO = HERE.parents[1]
BOX_PY = pathlib.Path(os.environ.get("BOX_PY", HERE / "box.py")).resolve()
REAL_TMP = pathlib.Path(os.environ.get("COURSE_TMP", pathlib.Path.home() / "course-work/tmp"))
NN = "90"; ROOMS = ("blind", "luna", "haiku"); LINES = 60; CHECKS = 6
MARKER = "HIDDEN_" + uuid.uuid4().hex
WITHHELD = "withheld: the output of the hidden test is kept outside git"

STARTER = "inline int twice(int) { return 0; }\n"
FAILS = "inline int twice(int x) { return x; }\n"
PASSES = "inline int twice(int x) { return x + x; }\n"
BROKEN = "inline int thrice(int x) { return 3 * x; }\n"   # no twice(): the compiler quotes every line of the hidden test that calls it
COURSE = {
    "qa/STUDENT.md": "How to work.\n",
    "content/m01/meta.json": json.dumps({"number": "01", "title": "Start", "introduces": ["int"]}),
    f"content/m{NN}/01-idea.md": "A lesson.\n",
    f"content/m{NN}/quiz.json": json.dumps([{"id": 1, "kind": "concept", "q": "2 + 2?", "options": ["3", "4"], "answer": 1}]),
    "CONTRACT.md": "M01 nk/base.hpp\n",
    "code/netkit/include/nk/base.hpp": "#pragma once\n",
    "code/testing/nktest.hpp": "#pragma once\n",
    "code/tools/tool.sh": "#!/bin/sh\n",
    "code/cmake/Course.cmake": "# build rules\n",
    "code/check.sh": "#!/bin/sh\n",
    f"code/m{NN}-demo/lab/starter/lab.hpp": "// to do\n",
}
# Both kinds of output are much longer than the 600 characters that the record used to hold.
HIDDEN_TEST = '#include "answer.hpp"\n#include <cstdio>\n' + "".join(f"int check{i}() {{ return twice({i}) == {2 * i}; }}   // {MARKER} check {i}\n" for i in range(1, CHECKS + 1)) + f"""
int main() {{
  if ({" && ".join(f"check{i}()" for i in range(1, CHECKS + 1))}) return 0;
  for (int i = 1; i <= {LINES}; ++i) std::printf("{MARKER} line %d\\n", i);
  return 1;
}}
"""
EXAM = {"task.md": "Write twice(int).\n", "starter/answer.hpp": STARTER, "reference/answer.hpp": PASSES, "hidden_test.cpp": HIDDEN_TEST}

# Passes box.py's smoke checks and runs every program, but breaks down on the one named in BREAK_ON: without a log, or with a log that names the hidden test.
VALGRIND = f"""#!/bin/sh
while :; do case "$1" in --log-file=*) log="${{1#--log-file=}}";; --*) ;; *) break;; esac; shift; done
log="${{log%.*}}.$$"; name="${{1##*/}}"
if [ "$name" = "$BREAK_ON" ]; then
  if [ "$BREAK_HOW" = log ]; then
    echo "valgrind: m_mallocfree.c:304 (get_bszB_as_is): Assertion 'bszB_lo == bszB_hi' failed." >"$log"
    echo "==$$==    at 0x1091C4: {MARKER}_trace() (hidden_test.cpp:3)" >>"$log"
  fi
  "$@"; echo "{MARKER} on stderr" >&2; exit 1
fi
if [ "$name $2" = "smoke freed" ]; then echo "Invalid read of size 4" >"$log"; exit 99; fi
: >"$log"; exec "$@"
"""

def write(root, files):
    for name, text in files.items():
        p = root / name; p.parent.mkdir(parents=True, exist_ok=True); p.write_text(text)
        if p.suffix == ".sh": p.chmod(0o755)

def mode(p): return oct(stat.S_IMODE(p.stat().st_mode))

class Grade(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        REAL_TMP.mkdir(parents=True, exist_ok=True); cls.dir = pathlib.Path(tempfile.mkdtemp(dir=REAL_TMP, prefix="box-grade-test-")).resolve(); cls.addClassCleanup(shutil.rmtree, cls.dir)
        cls.course, cls.work, cls.box, tmp = (cls.dir / n for n in ("course", "work", "box", "tmp")); cls.grading = cls.work / "grading"; cls.records = cls.course / "qa/students"
        write(cls.course, COURSE); write(cls.work / f"exam/m{NN}", EXAM); cls.box.mkdir(); tmp.mkdir()
        (cls.course / "hermes/scripts").mkdir(parents=True); shutil.copy(BOX_PY, cls.course / "hermes/scripts/box.py")
        for f in (HERE / "common.py", HERE / "evidence.py", HERE / "trial.py"): shutil.copy(f, cls.course / "hermes/scripts")
        for f in ("make_pack.py", "grade.py"): shutil.copy(REPO / "qa" / f, cls.course / "qa")
        write(cls.dir, {"bin/valgrind": VALGRIND}); (cls.dir / "bin/valgrind").chmod(0o755)
        if (REAL_TMP / "vg").exists(): (tmp / "vg").symlink_to(REAL_TMP / "vg")   # box.py's unpacked Valgrind, read only
        keep = {k: v for k, v in os.environ.items() if not k.startswith(("COURSE_", "GIT_"))}   # an inherited GIT_DIR would send the commit below to a real repository
        cls.env = {**keep, "GIT_CONFIG_GLOBAL": os.devnull, "GIT_CONFIG_NOSYSTEM": "1", "PYTHONDONTWRITEBYTECODE": "1",
                   "COURSE_ROOT": str(cls.course), "COURSE_WORK": str(cls.work), "COURSE_TMP": str(tmp), "COURSE_BOX": str(cls.box), "COURSE_PROFILES": str(cls.dir / "profiles")}
        cls.git("init", "-q"); cls.git("add", "."); cls.git("-c", "user.name=test", "-c", "user.email=test@invalid", "commit", "-qm", "course")
        r = cls.run_box("pack")
        if r.returncode: raise AssertionError(f"pack failed ({r.returncode}):\n{r.stdout}{r.stderr}")
        cls.uses_valgrind = "Valgrind" in r.stdout
        for who in ROOMS[1:]: room = cls.box / f"m{NN}" / who; pretend_log.write(cls.dir / "profiles", who, room, pretend_log.everything(room))   # both read the module. Nobody hands in a lab here, so both trials are void, and graded all the same

    @classmethod
    def git(cls, *args): return subprocess.run(["git", "-C", str(cls.course), *args], env=cls.env, check=True, capture_output=True, text=True).stdout

    @classmethod
    def run_box(cls, cmd, umask=0o022, **env):
        return subprocess.run([sys.executable, str(cls.course / "hermes/scripts/box.py"), cmd, NN], env={**cls.env, **env}, capture_output=True, text=True, umask=umask)

    def setUp(self): self.addCleanup(self.clear)
    def clear(self):
        for name in ("answers.json", "student_report.json"): (self.box / f"m{NN}/blind" / name).unlink(missing_ok=True)
        self.work.chmod(0o755); shutil.rmtree(self.records, ignore_errors=True)
        if self.grading.is_symlink() or self.grading.is_file(): self.grading.unlink()
        elif self.grading.exists(): self.grading.chmod(0o700); shutil.rmtree(self.grading)

    def stored(self, who): return self.grading / f"m{NN}-{who}.txt"
    def record(self, who): return json.loads((self.records / f"m{NN}-{who}.json").read_text())

    def grade(self, code=0, umask=0o022, breaks=None, **answers):
        """Hand in these answers (the unchanged starter where none is named) and grade. breaks: how the stand-in Valgrind breaks down on luna's. In every case the marker stays out of the repository and off the screen."""
        for who in ROOMS: (self.box / f"m{NN}" / who / "task/answer.hpp").write_text(answers.get(who, STARTER))
        fake = {"PATH": f"{self.dir / 'bin'}:{self.env['PATH']}", "BREAK_ON": f"exam-{NN}-luna", "BREAK_HOW": breaks} if breaks else {}
        r = self.run_box("grade", umask, **fake); said = r.stdout + r.stderr
        self.assertEqual(r.returncode, code, said.replace(MARKER, "<marker>"))
        leaks = [str(p.relative_to(self.course)) for p in self.course.rglob("*") if p.is_file() and MARKER.encode() in p.read_bytes()]
        self.assertEqual(leaks, [], "the marker is in the repository"); self.assertFalse(MARKER in said, "the marker is on the screen")
        new = self.git("status", "--porcelain", "-uall").split("\n")[:-1]   # objects in .git are compressed, so see that grade added only records
        self.assertLessEqual(set(new), {f"?? qa/students/m{NN}-{who}.json" for who in ROOMS})
        return r

    def assertOutput(self, who, *parts):
        """This student's record has the fixed text, and the private file has everything."""
        self.assertEqual(self.record(who)["transfer_output"], WITHHELD); self.assertIs(self.record(who)["transfer_passed"], False)
        text = self.stored(who).read_text(); self.assertEqual([p for p in parts if p not in text], [])
        self.assertEqual((mode(self.grading), mode(self.stored(who))), ("0o700", "0o600"))

    def assertNoOutput(self, who, passed):
        self.assertNotIn("transfer_output", self.record(who)); self.assertIs(self.record(who)["transfer_passed"], passed); self.assertFalse(self.stored(who).exists())

    TRIALS = [f"{NN} {who:6} trial void: no lab handed in" for who in ROOMS[1:]]
    def again(self, who): return f"{NN} {who:6} the trial is void, this score says nothing. Once more, with the same pack: box.py pack {NN} {who}, then a new card for {who}"
    ALL_LINES = [f"{MARKER} line {i}\n" for i in range(1, LINES + 1)]
    ALL_CHECKS = [f"{MARKER} check {i}\n" for i in range(1, CHECKS + 1)]

    def test_failed_test(self):
        r = self.grade(blind=FAILS, luna=FAILS); self.assertOutput("blind", *self.ALL_LINES); self.assertOutput("luna", *self.ALL_LINES)
        self.assertEqual(r.stdout.split("\n")[1:], [*self.TRIALS, f"{NN} blind  quiz none/12  new task failed", f"{NN} luna   quiz none/12  new task failed  lab not handed in", self.again("luna"),
                                                    f"{NN} haiku  quiz none/12  new task not handed in  lab not handed in", self.again("haiku"), ""])
        self.assertEqual(list(self.record("luna")), ["student", "module", "trial", "quiz", "quiz_problem", "transfer_passed", "transfer_output", "lab_verified", "report", "evidence"])

    def test_compile_error_that_quotes_the_hidden_test(self):
        self.grade(luna=BROKEN); self.assertOutput("luna", "does not compile: ", *self.ALL_CHECKS)

    def test_pass_and_not_handed_in(self):
        self.grade(luna=PASSES); self.assertNoOutput("luna", True)
        for who in ("blind", "haiku"): self.assertNoOutput(who, None)

    def test_nothing_stale_after_an_earlier_failure(self):
        self.grade(blind=FAILS, luna=FAILS, haiku=BROKEN)
        for who in ROOMS: self.assertOutput(who, MARKER)
        self.grade(luna=PASSES, haiku=FAILS)
        self.assertNoOutput("blind", None); self.assertNoOutput("luna", True); self.assertOutput("haiku", *self.ALL_LINES)
        self.assertNotIn("does not compile", self.stored("haiku").read_text()); self.assertEqual([p.name for p in self.grading.iterdir()], [f"m{NN}-haiku.txt"])

    def hand_in(self, **files):
        for name, text in files.items(): (self.box / f"m{NN}/blind" / f"{name}.json").write_text(text)
    def private(self): return self.grading / f"m{NN}-blind-reasons.json"

    def test_the_reasons_of_the_blind_student_are_private(self):
        report = {"answers": {"1": {"guess": True, "reason": f"{MARKER} it looks even"}}, "task_solved": False}
        self.hand_in(answers='{"1": 1}', student_report=json.dumps(report)); r = self.grade(umask=0)      # grade() finds the marker if it is in the repository or on the screen
        self.assertIn(f"{NN} blind  quiz 1/12  new task not handed in  reasons 1/12\n", r.stdout); kept = json.loads(self.private().read_text())
        self.assertEqual((kept["chosen"], kept["report"], kept["pack_id"]), ({"1": 1}, report, self.record("blind")["evidence"]["pack_id"])); self.assertEqual((mode(self.grading), mode(self.private())), ("0o700", "0o600"))
        self.assertEqual(list(self.record("blind")), ["student", "module", "quiz", "transfer_passed", "evidence"])
        (self.box / f"m{NN}/blind/answers.json").unlink(); self.grade(); self.assertFalse(self.private().exists(), "the old reasons would pass for new ones")

    def test_missing_or_useless_reasons_are_counted_and_stop_nothing(self):
        for report in (None, "no JSON", "[]", '{"answers": [1]}', '{"answers": {"1": "because"}}', '{"answers": {"1": {"guess": true, "reason": " "}}}'):
            with self.subTest(report): self.clear(); self.hand_in(answers='{"1": 1}', **({"student_report": report} if report else {})); self.assertIn("quiz 1/12  new task not handed in  reasons 0/12\n", self.grade().stdout); self.assertTrue(self.private().exists())
        self.clear(); secret = self.dir / "secret.json"; secret.write_text('{"answers": {"1": {"reason": "not from the room"}}}'); self.addCleanup(secret.unlink)
        self.hand_in(answers='{"1": 1}'); (self.box / f"m{NN}/blind/student_report.json").symlink_to(secret); self.assertIn("reasons 0/12", self.grade().stdout); self.assertNotIn("not from the room", self.private().read_text())

    def test_reasons_that_cannot_be_kept_private_give_no_record(self):
        self.private().mkdir(parents=True); self.hand_in(answers='{"1": 1}'); r = self.grade(code=2); self.assertIn("cannot keep the reasons for blind private", r.stderr); self.assertFalse((self.records / f"m{NN}-blind.json").exists())

    def test_modes_do_not_depend_on_umask_or_on_what_was_there(self):
        for before in (0o777, 0o500):
            with self.subTest(folder=oct(before)):
                self.grading.mkdir(exist_ok=True); self.grading.chmod(0o700); self.stored("luna").write_text("old"); self.stored("luna").chmod(0o666); self.grading.chmod(before)
                self.grade(umask=0, luna=FAILS); self.assertOutput("luna", *self.ALL_LINES)

    def refused(self, breaks=None):
        """blind passes and is recorded. luna gets no verdict, because the output cannot be stored or Valgrind breaks down: exit 2, and her earlier record stays as it was."""
        old = '{"earlier": "record"}\n'; write(self.records, {f"m{NN}-luna.json": old})
        r = self.grade(code=2, breaks=breaks, blind=PASSES, luna=FAILS); self.assertIn("infrastructure error, no verdict", r.stderr); self.assertNotIn("luna   quiz", r.stdout)
        self.assertNoOutput("blind", True); self.assertEqual((self.records / f"m{NN}-luna.json").read_text(), old); self.assertFalse((self.records / f"m{NN}-haiku.json").exists()); return r

    @unittest.skipIf(os.geteuid() == 0, "root can write everywhere")
    def test_output_folder_cannot_be_made(self): self.work.chmod(0o500); self.refused()

    def test_output_folder_is_a_file(self): self.grading.write_text(""); self.refused()

    def test_output_folder_is_a_link_into_the_repository(self):
        inside = self.course / "qa/students/m90"; inside.mkdir(parents=True); self.grading.symlink_to(inside)
        r = self.grade(code=2, luna=FAILS); self.assertIn("link", r.stderr); self.assertEqual(list(inside.iterdir()), [])

    def test_output_file_cannot_be_replaced(self): self.stored("luna").mkdir(parents=True); self.refused()

    def breakdown(self, how, *parts):
        """The screen gets the fixed message and nothing else, the private file gets everything."""
        if not self.uses_valgrind: self.skipTest("ASan works here, so box.py never starts Valgrind")
        r = self.refused(breaks=how); path = self.stored("luna"); text = path.read_text()
        self.assertEqual(r.stderr, f"infrastructure error, no verdict: Valgrind failed on the answer of luna; it needs libc6-dbg of the same version as libc6. Its output can quote the hidden test, so it is only in {path}\n")
        self.assertEqual(r.stdout.split("\n")[1:], [*self.TRIALS, f"{NN} blind  quiz none/12  new task passed", ""])
        self.assertEqual([p for p in (*self.ALL_LINES, f"{MARKER} on stderr\n", *parts) if p not in text], [])
        self.assertEqual((mode(self.grading), mode(path)), ("0o700", "0o600"))

    def test_valgrind_leaves_no_log(self): self.breakdown("no log")

    def test_valgrind_breaks_down_with_a_stack_trace(self): self.breakdown("log", "valgrind: m_mallocfree.c", f"{MARKER}_trace() (hidden_test.cpp:3)")

    def test_valgrind_breaks_down_and_its_output_cannot_be_stored(self):
        if not self.uses_valgrind: self.skipTest("ASan works here, so box.py never starts Valgrind")
        self.grading.write_text("")
        for how in ("no log", "log"):
            with self.subTest(how): self.assertIn("cannot keep the output of the hidden test for luna private", self.refused(breaks=how).stderr)

    def test_nothing_stale_after_a_breakdown(self):
        self.breakdown("log"); self.grade(luna=PASSES); self.assertNoOutput("luna", True); self.assertEqual(list(self.grading.iterdir()), [])
        self.clear(); self.breakdown("log"); self.grade(luna=FAILS); self.assertOutput("luna", *self.ALL_LINES); self.assertNotIn("valgrind: ", self.stored("luna").read_text())

if __name__ == "__main__": unittest.main(verbosity=2)
