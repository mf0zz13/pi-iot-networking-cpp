#!/usr/bin/env python3
"""Do the release scripts hold back what they must, and let through what they may?
  python3 qa/test_release_gates.py            all tests, about five minutes on the studio Pi
  python3 qa/test_release_gates.py Wired      one class; add -f to stop at the first failure
  SCRIPTS=/path/to/hermes/scripts python3 qa/test_release_gates.py      test another version of the scripts

Every test makes an invented course with its own origin (a folder), rooms, hidden task and bench, and runs the real scripts in it.
Nothing here touches the real course, GitHub, the rooms, a hidden task or the bench Pi. ssh and rsync are replaced by programs that
stay on this machine, and no C++ is compiled: the invented check.sh and compiler only look for the word `works` in a file."""
import importlib.util, json, os, pathlib, shutil, subprocess, sys, tempfile, unittest
REPO = pathlib.Path(__file__).resolve().parent.parent
SCRIPTS = pathlib.Path(os.environ.get("SCRIPTS", REPO / "hermes/scripts")).resolve()
TMP = pathlib.Path(os.environ.get("COURSE_TMP", pathlib.Path.home() / "course-work/tmp")); NN = "90"; CODE = f"code/m{NN}-demo"
APPROVED = "https://github.com/mf0zz13/pi-iot-networking-cpp.git"; BASELINE = "qa/bench/baseline.json"

KINDS = ("concept", "applied", "course")
QUIZ = [{"id": i + 1, "kind": KINDS[i % 3], "q": f"question {i}", "options": ["a", "b", "c", "d"], "answer": i % 4, "explain": "because"} for i in range(12)]
META = {"number": NN, "slug": "demo", "title": "Demo", "part": "Part 9", "hours": 1, "summary": "", "outcomes": [], "builds": "", "introduces": ["x"], "lessons": [{"file": "01-idea.md", "minutes": 20}],
        "tutorial": {"minutes": 10}, "lab": {"minutes": 20}, "review": {"minutes": 10}}
CHECK = """#!/bin/sh
# Invented: no compiler. It needs BUILD_ROOT, so a script that would build inside the course fails here.
cd "$(dirname "$0")"; : "${BUILD_ROOT:?a build inside the course}"; mkdir -p "$BUILD_ROOT"; lab=${2:-starter}
if [ "${SAN:-0}" = 1 ] && [ -e "$HOME/no-valgrind" ]; then echo "SAN=1: ASan cannot start on this kernel; install valgrind and matching libc6-dbg"; exit 1; fi
if grep -q works m$1-*/lab/$lab/lab.hpp; then echo "1/1 passed"; else echo "0/1 passed"; exit 1; fi
"""
SITE = """import pathlib, sys
here = pathlib.Path(__file__).parent
if (here / "broken").exists() or (here.parent / ".git").is_dir() and (here.parent.parent / "site-fails-on-main").exists(): sys.exit("the website is broken")
(here / "dist").mkdir(exist_ok=True)
"""
COURSE = {
    ".gitignore": "build/\n__pycache__/\nsite/dist/\n", "README.md": "# Demo\n", "STATUS.md": "# Status\n", "SYLLABUS.md": "", "CONTRACT.md": f"M01 nk/base.hpp\nM{NN} nk/mine.hpp\nM91 nk/later.hpp\n",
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
# box.py with the compiler replaced. Works for the version on main and for the one on course/m20, which first tests its memory checkers.
FAKE_BOX = """import sys
sys.path.insert(0, sys.argv.pop(1)); import box
box.compile_task = lambda nn, answer, tag: ("works" in answer.read_text(), "it does not work")
box.checkers = lambda: None
{"pack": box.pack, "grade": box.grade}[sys.argv[1]](sys.argv[2])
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
        self.env = {**keep, "PATH": f"{self.dir}/bin:{os.environ['PATH']}", "COURSE_WORK": str(self.work), "COURSE_TMP": str(self.work / "tmp"), "COURSE_BOX": str(self.dir / "box"), "COURSE_BENCH": "bench",
                    "GIT_CONFIG_GLOBAL": str(self.dir / "gitconfig"), "GIT_CONFIG_NOSYSTEM": "1", "PYTHONDONTWRITEBYTECODE": "1"}
        write(self.main, COURSE); (self.main / "hermes/scripts").mkdir()
        for f in SCRIPTS.glob("*.py"): shutil.copy(f, self.main / "hermes/scripts")
        for f in ("lint.py", "grade.py", "make_pack.py"): shutil.copy(REPO / "qa" / f, self.main / "qa")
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
    def box(self, cmd, **kw): return self.do(sys.executable, self.dir / "box_driver.py", self.tree / "hermes/scripts", cmd, NN, at=self.tree, **kw)
    def wired(self, *args, **kw): return self.script("wired.py", *args, **kw)
    def pipeline(self, *args, **kw): return self.script("pipeline.py", *args, at=self.main, **kw)
    def wiring(self, leds, sensor): write(self.work, {"bench.json": json.dumps({"leds_wired": leds, "sensor_wired": sensor, "allow": []})})
    def edit(self, name, old, new, at=None): p = (at or self.tree) / name; t = p.read_text(); self.assertIn(old, t); p.write_text(t.replace(old, new))
    def commit(self, message="work", at=None): self.git("add", ".", at=at or self.tree); self.git("commit", "-qm", message, at=at or self.tree)
    def json(self, name, at=None): return json.loads(((at or self.tree) / name).read_text())
    def put(self, name, data): write(self.tree, {name: json.dumps(data)})

    # --- the steps of a module
    def study(self, wrong=0, lab=True, task=True, who=("blind", "luna", "haiku")):
        for w in who:
            room = self.dir / f"box/m{NN}" / w; good = 12 - wrong if w != "blind" else 3
            write(room, {"answers.json": json.dumps({q["id"]: q["answer"] if i < good else (q["answer"] + 1) % 4 for i, q in enumerate(QUIZ)}), "task/answer.hpp": "// works\n" if task and w != "blind" else "// tried\n"})
            if w != "blind": write(room, {"student_report.json": "{}", f"{CODE}/lab/starter/lab.hpp": "// works\n" if lab else "// tried\n"})
    def students(self, **kw): self.box("pack"); self.study(**kw); self.box("grade")
    def findings(self): self.put(f"qa/findings/m{NN}.json", {"checked": ["all"], "findings": []})
    def bench(self, code=0): return self.script("bench.py", "test", NN, code=code)
    def report(self, *more, code=0): return self.wired("report", NN, "--by", "course-checker", *more, code=code)
    def ready(self):
        """Everything done that can be done without wires."""
        self.students(); self.findings(); self.bench(); self.wired("scan", NN, "--write"); self.report(); self.commit("results")
    def gate(self, code, at=None):
        self.script("gate.py", NN, "--ready", code=code, at=at); g = self.json(f"qa/gates/m{NN}.json"); return {c["check"]: c["state"] for c in g["checks"] if c["state"] != "ok"}, g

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
        self.ready(); self.students(wrong=3, lab=False, task=False); self.commit(); open_ = self.gate(1)[0]
        self.assertEqual({open_[k] for k in ("student luna: lab passed", "student luna: quiz 10 of 12 or better", "a student passed the new task")}, {"failed"})
    def test_a_student_who_stopped_half_way_did_not_fail(self):
        self.ready(); self.students(who=("blind", "luna")); self.commit(); open_ = self.gate(2)[0]
        self.assertEqual({v for k, v in open_.items() if "haiku" in k}, {"no verdict"}); self.assertNotIn("a student passed the new task", open_)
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
    def test_which_sentences_claim_it(self):
        write(self.dir, {"claims.py": "import sys; sys.path.insert(0, 'hermes/scripts'); import pathlib, wired; print(len(wired.claims(pathlib.Path(sys.argv[1]))))"})
        def hits(text): write(self.dir, {"text/STATUS.md": text}); return int(self.do(sys.executable, "-B", self.dir / "claims.py", self.dir / "text", at=self.tree).stdout)
        for s in ("All hardware checks passed.", "Every wired check has passed.", "Bench tests: all passed", "**Hardware checks** and more. The wired checks are complete.", "All tests on the breadboard passed.", "12 of 12 hardware checks passed", "Nothing is left to do: all hardware checks passed.", "It is hardware-verified.",
                  "We tested every lab on the wired bench.", "We tested every lab\non the **wired bench**.", "Every lab has been run on the breadboard.", "All labs passed on the real breadboard.", "On the wired bench, every lab passed.", "We completed all 12 wired checks.", "The wired review is complete.", "Everything works on the real hardware.",
                  "I checked modules 1, 2 and 3 on the wired bench.", "The labs were not only simulated: we tested every lab on the wired bench.", "We tested 23 of 23 labs on the wired bench.",
                  "All hardware **checks** passed.", "All *hardware* checks passed.", "All __hardware__ checks passed.", "All hardware _checks_ passed.", "_All hardware checks passed_", "**All hardware checks passed.**", "***All** hardware checks* passed.", "All hard**ware** checks passed.", "All `hardware` checks passed.",
                  "**12** of 12 hardware checks passed", "It is __hardware-verified__.", "Every **module** was tested on the real Pi.", "All hardware <b>checks</b> passed.", "All <span class=\"x\">hardware</span> checks <em>passed</em>.", "All [hardware checks](qa/wired) passed.", "All **[hardware checks][1]** passed.", "All [hardware <b>checks</b>](qa/wired) passed.",
                  "[No open findings](qa/findings)\nAll hardware checks passed.", "All hardware&nbsp;checks passed.",
                  # an excuse in another item, paragraph, line or clause is none
                  "- No open findings\n- All hardware **checks** passed.", "Quiz score: **3** of **12**\n\nAll checks on the real hardware passed.", "Quiz score: 3 of 12\nAll checks on the real hardware passed.", "No open findings\n\nAll hardware checks passed.", "## Nothing left\nAll hardware checks passed.", "Nothing left\n---\nAll hardware checks passed.",
                  "- No open findings\n  - All hardware checks passed.", "> No open findings\n>\n> All hardware checks passed.", "No open findings\n> All hardware checks passed.", "No open findings  \nAll hardware checks passed.", "```\nNo open findings\nAll hardware checks passed.\n```", "| Quiz | 3 of 12\n| --- | ---\nWe tested every lab on the wired bench.",
                  "- No lab was tested twice\n- We passed everything on the wired bench.", "No lab was tested twice\n\nOn the wired bench, every lab passed.", "No open findings and all hardware checks passed.", "3 of 12 quizzes passed, every lab was tested on the wired bench.", "The quiz gave 3 of 12 and we tested every lab on the wired bench.", "No open findings - all hardware checks passed.", "1. - No open findings -- hardware checks passed.",
                  # another clause of the same sentence, whatever joins it
                  "No open findings but the hardware **checks** passed.", "No open findings and the wired checks are complete.", "There are no known problems, so all hardware checks passed.", "The website is not ready but the labs were tested on the wired bench.", "Nothing is left to do and Mike completed all wired checks.",
                  "3 of 12 quizzes passed but the hardware checks passed.", "Quiz score: 3 of 12 Hardware checks passed.", "3 of 12 wired checks passed, it is hardware-verified.", "| 3 of 12 wired checks passed | It is hardware-verified. |", "There is no doubt that all hardware checks passed.",
                  "It was not simulated but tested on the wired bench.", "No open findings and hardware-verified.", "All labs ran without errors on the wired bench.", "Until today all hardware checks passed.", "The wired checks wait\n\nOn the wired bench, every lab passed.",
                  # an unknown word between the excuse and the claim: then it is not the claim's excuse
                  "Nobody reported any missing pages and the course is hardware-verified.", "Nobody reported any missing pages and the course is **hardware-verified**.", "Nobody reported that a page is missing and the course is hardware-verified.", "If you have questions ask Mike and the course is hardware-verified.",
                  "The labs were not just tested on the wired bench.", "Believe it or not the hardware checks passed.", "We tested 3 of 12 pages and every lab on the wired bench.", "No LED on the breadboard broke and all labs passed.", "There is no lab that was not tested on the wired bench.",
                  "We completed all 12 wired checks\n\nEvery lab will be tested on the wired bench.", "3 of 12 hardware checks passed On the wired bench, every lab passed.",
                  # an adverb that turns "not" round, or one in an unrelated statement
                  "The course is not merely hardware-verified.", "We have not only tested every lab on the wired bench.", "The labs were not formally but independently tested on the wired bench.", "The website is not currently ready and the course is currently hardware-verified.", "No open findings currently hardware-verified.", "The course is currently marked as hardware-verified.",
                  # the "not" belongs to another verb or adjective, or a second finite verb begins the real statement
                  "We did not tally and subsequently tested every lab on the wired bench.", "We did not tally and subsequently **tested every lab on the wired bench**.", "We did not manually tally and at this stage independently verified the course on the real hardware.", "The setup was not orderly and finally tested on the wired bench.",
                  "We did not run and tested every lab on the wired bench.", "What we did not do was tested on the wired bench.", "What we did not do manually has been tested on the wired bench.", "The labs that are not early have been tested on the wired bench.", "The labs that are not now have been tested on the wired bench.",
                  # a line that ends inside the claim is a space
                  "All **hardware\nchecks** passed.", "All hardware\nchecks passed.", "> All **hardware\n> checks** passed.", "- All hardware\n  checks passed.", "All hardware  \nchecks passed.", "All hardware<br>checks passed.", "It is hardware\nverified.", "Every lab\nwas tested on\nthe real Pi.", "All hardware\u00a0checks passed.", "```All hardware checks passed.```"): self.assertEqual(hits(s), 1, s)
        for s in ("Not all hardware checks passed.", "The ordinary tests passed on the bench Pi.", "3 of 12 hardware checks passed.", "3 of the 12 wired checks passed", "No hardware check has passed yet.", "Wait until all wired checks are done.", "The hardware checks have not passed.", "This is not yet hardware-verified.",
                  "We have not tested every lab on the wired bench.", "None of the labs was tested on the wired bench.", "The labs haven't been tested on the wired bench.", "Every lab will be tested on the wired bench.", "The labs still have to be tested on the wired bench.", "We tested 3 of 12 labs on the wired bench.", "On the wired bench, nothing has been tested yet.",
                  "The software is done, the wired checks wait.", "The ordinary tests passed, the rest waits on the wired bench.", "The labs were tested on a PC, not on the wired bench.", "Hardware steps were checked with simulated pins and sensor.",
                  "**Not** all hardware **checks** passed.", "All hardware checks have **not** passed.", "**3** of 12 hardware checks passed.", "3 of **12** wired checks passed.", "**3 of the 12** wired checks passed", "No hardware check has **passed** yet.", "This is __not yet__ hardware-verified.", "We tested **3** of 12 labs on the **wired bench**.",
                  "Hardware checks: **none** passed.", "<b>Not</b> all hardware <b>checks</b> passed.", "* Hardware checks\n* Passed quizzes: 12", "The file hardware_checks passed_tests.json is empty.",
                  "**Not\nall** hardware **checks\npassed**.", "**3 of\n12** hardware\nchecks passed.", "> Not all\n> hardware checks passed.", "- Not all\n  hardware checks passed.", "The labs will be\ntested on the wired bench.", "Wait until\nMike has done all wired checks.", "Wait until the LEDs are wired and all hardware checks have passed.", "We have not built and tested the labs on the wired bench.",
                  "3 of the 12 labs, all in part 1, were tested on the wired bench.", "No lab - not even the first - passed on the breadboard.", "3 of 12 labs - all in part 1 - were tested on the wired bench.", "- 3 of 12 hardware checks passed\n- Not all wired checks passed", "## Hardware\n\nChecks passed: 3 quizzes",
                  # the excuse belongs to the claim, wherever the line ends and whatever has a capital
                  "3 of the 12 **Hardware** checks passed.", "3 of the 12\n**Hardware** checks passed.", "**Not** All Hardware Checks Passed", "None of the\nHardware checks passed.", "It is not\nHermes that tested the labs on the wired bench.", "[3 of 12](qa/wired) hardware checks passed.", "This is <b>not</b> yet hardware-verified.",
                  "No open findings but no hardware check has passed yet.", "No open findings but only 3 of 12 hardware checks passed.", "The software is ready but the labs were never tested on the wired bench.", "No module is hardware-verified.", "3 of 12 labs were verified on the real hardware.", "No open findings were verified on the real hardware.",
                  "None of the labs and the quizzes has been tested on the wired bench.", "Neither the LED nor the sensor was tested on the wired bench.", "We cannot say that the hardware checks passed.", "There is no proof that all hardware checks passed.",
                  "Nobody reported that the course is hardware-verified.", "Nothing in this course is hardware-verified.", "No part of the course has been verified on the real hardware.", "It is unknown whether the hardware checks passed.", "There is no evidence yet that the labs were tested on the wired bench.", "Do not say \"hardware-verified\" before the register does.",
                  "The course is not, as of today, hardware-verified.", "The software passed - the hardware checks have not been done.", "We have not tested every lab on the wired bench\n- The labs should be tested on the wired bench next.", "We have not tested the labs on the wired bench, all quizzes passed.", "Checked with a simulated sensor\nNot all hardware checks passed.",
                  # an adverb between "not" and the claim: still the same denial
                  "The course is not currently hardware-verified.", "The course is not currently **hardware-verified**.", "We have not independently tested every lab on the wired bench.", "The course is *not currently*\nhardware-verified.", "The course is not, at present, hardware-verified.", "The course is not (yet) hardware-verified.", "The course is no longer hardware-verified.",
                  "The labs have not all been tested on the wired bench.", "3 of 12 modules are currently hardware-verified.", "We do not currently claim that the course is hardware-verified.", "No module is marked as hardware-verified.", "The labs will probably be tested on the wired bench.", "The labs were not built or independently tested on the wired bench.",
                  "We have not fully and independently tested every lab on the wired bench.", "The labs were not photographically or electrically tested on the wired bench.", "The labs cannot possibly have been tested on the wired bench.", "The labs were not run and tested on the wired bench.", "The labs were not, unfortunately, tested on the wired bench.", "The labs never were tested on the wired bench.", "The course no longer is hardware-verified.", "The labs have not photographically been tested on the wired bench.",
                  "The software passed\n\nThe hardware checks have not passed.", "- The rest waits on the wired bench\n- The ordinary tests passed"): self.assertEqual(hits(s), 0, s)
    def test_a_line_end_never_changes_the_answer(self):
        """Markdown shows a line end inside a paragraph as a space. So every space of a sentence may be one, alone or all together."""
        write(self.dir, {"wrap.py": """import json, sys; sys.path.insert(0, 'hermes/scripts'); import wired
for t in json.load(sys.stdin):
    at = [i for i, c in enumerate(t) if c == ' ']; every = [t, *(t[:i] + '\\n' + t[i + 1:] for i in at), t.replace(' ', '\\n')]
    print(json.dumps([t, len(every), sorted({bool(wired.claiming(x, 'x')) for x in every})]))
"""})
        claim = ["No open findings but the hardware **checks** passed.", "No open findings All hardware checks passed.", "Quiz score: 3 of 12 Hardware checks passed.", "The website is not ready and we tested every lab on the wired bench.", "The quizzes were never tested I checked every lab on the wired bench.", "The website is not ready On the wired bench, every lab passed.", "Nobody but Mike tested the labs on the wired bench.", "Nobody reported any missing pages and the course is hardware-verified."]
        honest = ["3 of the 12 **Hardware** checks passed.", "**Not** all Wired checks passed.", "It is not Hermes that tested the labs on the wired bench.", "Wait until Mike has done all wired checks.", "3 of 12 labs were tested on the Wired bench.", "Nobody said that the Hardware checks passed."]
        r = subprocess.run([sys.executable, "-B", self.dir / "wrap.py"], cwd=self.tree, env=self.env, input=json.dumps(claim + honest), capture_output=True, text=True); self.assertEqual(r.returncode, 0, r.stderr)
        got = [json.loads(l) for l in r.stdout.splitlines()]; self.assertEqual([(t, a) for t, n, a in got], [(t, [True]) for t in claim] + [(t, [False]) for t in honest]); self.assertGreater(sum(n for _, n, _ in got), 100)
    def test_an_unrelated_statement_never_excuses_a_claim(self):
        """The first statement uses only words that an excuse may contain, or a verb of saying. Whatever joins it to the claim, the claim is found."""
        write(self.dir, {"every.py": """import json, sys; sys.path.insert(0, 'hermes/scripts'); import wired
for t in json.load(sys.stdin):
    if not wired.claiming(t, 'x'): print(t)
"""})
        first = [f"{n} {v}" for n in ("Nobody", "No lab", "None of the labs", "Neither the lab nor the quiz", "The website is not", "The labs are not yet") for v in ("is wired", "was built", "ready", "tested", "complete")] + ["There is no website", "3 of 12 labs are ready", "3 of 12 quizzes passed", "The labs will be ready", "The website can be built"]
        first += [f"{n} {v} {o}" for n in ("Nobody", "None of the students") for v in ("reported", "said", "claimed", "knows", "confirmed", "noticed") for o in ("any missing pages", "it", "the quiz", "an error", "that pages are missing", "the labs")] + [f"We {n} {v} {o}" for n in ("cannot", "did not") for v in ("say", "report", "show") for o in ("much", "the quiz", "that pages are missing")]
        texts = [f"{f}{j}{c}" for f in first for j in (" and ", " but ", " so ", " yet ", ", ", " - ", " when ", " since ") for c in ("the course is hardware-verified.", "the hardware **checks** passed.", "we tested every lab on the wired bench.", "the labs were verified on the real hardware.")]
        r = subprocess.run([sys.executable, "-B", self.dir / "every.py"], cwd=self.tree, env=self.env, input=json.dumps(texts), capture_output=True, text=True); self.assertEqual((r.returncode, r.stdout), (0, ""), r.stderr); self.assertGreater(len(texts), 3000)
    def test_an_adverb_is_part_of_the_denial(self):
        """"Not currently" denies as much as "not", "not merely" denies nothing. And no adverb carries a "not" over to another statement."""
        write(self.dir, {"every.py": """import json, sys; sys.path.insert(0, 'hermes/scripts'); import wired
for t, want in json.load(sys.stdin):
    if bool(wired.claiming(t, 'x')) != want: print(want, t)
"""})
        texts = [(f"{f} {a} {m}{c}", a in turns) for turns in [("only", "merely", "simply", "solely", "mainly")] for a in ("currently", "independently", "presently", "formally", "officially", "personally", "successfully", "at present", "now", "fully and independently", *turns) for m in ("", "**", "_")
                 for f, c in (("The course is not", f"hardware-verified{m}."), ("The course isn't", f"hardware-verified{m}."), ("We have not", f"tested{m} every lab on the wired bench."), ("The labs have not been", f"tested{m} on the wired bench."), ("Nobody has", f"tested{m} the labs on the wired bench."))]
        texts += [(f"{f}{j}{c}", True) for a in ("currently", "formally", "still", "at present") for f in (f"The website is not {a} ready", f"Nobody {a} reported any missing pages", f"The quizzes were not {a} read", f"No findings are {a} open", f"No open findings {a}", f"3 of 12 quizzes are {a} open") for j in (" and ", " but ", " ", ", ", " - ", f" and {a} ")
                  for c in ("the course is hardware-verified.", f"the course is {a} **hardware-verified**.", "the hardware **checks** passed.", f"we {a} tested every lab on the wired bench.")]
        r = subprocess.run([sys.executable, "-B", self.dir / "every.py"], cwd=self.tree, env=self.env, input=json.dumps(texts), capture_output=True, text=True); self.assertEqual((r.returncode, r.stdout), (0, ""), r.stderr); self.assertGreater(len(texts), 700)
    def test_a_not_ends_with_its_verb_group(self):
        """"Did not tally and subsequently tested": the "not" belongs to "tally". A word in -ly can be a verb or an adjective, and a second finite verb begins another statement."""
        write(self.dir, {"every.py": """import json, sys, time; sys.path.insert(0, 'hermes/scripts'); start = time.time(); import wired
if time.time() - start > 5: print('slow to load')
for t, want in json.load(sys.stdin):
    if bool(wired.claiming(t, 'x')) != want: print(want, t)
start = time.time(); wired.claiming('no lab that we have ' + 'currently or ' * 25 + 'x hardware-verified', 'x')
if time.time() - start > 5: print('slow')
"""})
        said = ("tested every lab on the wired bench.", "**tested every lab on the wired bench**.", "verified the course on the real hardware."); state = ("tested on the wired bench.", "**hardware-verified**.")
        between = ("", "subsequently ", "at this stage independently ", "now ", "still "); verbs = ("tally", "rally", "sully", "apply", "comply", "reply", "run"); plain = ("orderly", "friendly", "early", "daily", "chilly")
        texts = [(f"{f} {m}{v} and {a}{c}", True) for f in ("We did not", "Mike didn't", "We cannot", "We never", "Nobody did", "If they did not") for m in ("", "manually ", "currently ") for v in verbs for a in between for c in said]
        texts += [(f"{f} {v} {j} {a}{c}", True) for f in ("The setup is not", "The labs were never", "The course is no longer") for v in plain for j in ("and", "yet") for a in between for c in state]
        texts += [(f"{f} {v}{m} {b} {a}{c}", True) for f in ("What we did not", "The labs that we could not", "The labs nobody did") for v in (*verbs, "do", "have", "get") for m in ("", " manually", " so far") for b in ("was", "were", "has been", "have been") for a in between for c in state]
        texts += [(f"{f} {a} {c}", False) for f, l in (("The course is not", state[1:]), ("We have not", said), ("The labs will not have been", state[:1]), ("The labs cannot be", state), ("Nobody has", said)) for a in ("currently", "formally or independently", "fully and independently", "photographically", "photographically or electrically", "so far", "yet formally") for c in l]
        r = subprocess.run([sys.executable, "-B", self.dir / "every.py"], cwd=self.tree, env=self.env, input=json.dumps(texts), capture_output=True, text=True); self.assertEqual((r.returncode, r.stdout), (0, ""), r.stderr); self.assertGreater(len(texts), 3000)
    def test_only_mike_can_have_waived(self):
        self.ready(); f = f"qa/bench/m{NN}-tests.json"; t = self.json(f); del t["runs"]["plain"]; self.put(f, t); r = self.json(f"qa/bench/m{NN}.json"); r.update(verdict="waived by Mike", waiver="go"); self.put(f"qa/bench/m{NN}.json", r); self.commit(); open_ = self.gate(1)[0]
        self.assertEqual((open_["ordinary tests passed on the bench Pi"], open_["bench verdict by a checker"]), ("missing", "failed")); r["by"] = "Mike"; self.put(f"qa/bench/m{NN}.json", r); self.commit(); self.gate(0)
    def test_no_text_may_claim_it(self):
        self.ready(); self.edit("README.md", "# Demo", "# Demo\n\nThis course is not yet hardware-verified."); self.commit(); self.gate(0)
        self.edit("README.md", "not yet ", ""); self.commit(); self.assertEqual(self.gate(1)[0]["no text claims that the hardware was checked"], "failed"); self.assertIn("claims that the hardware", self.pipeline("preflight", NN, code=1).stderr)
    def test_mikes_waiver_releases_but_proves_nothing(self):
        self.ready(); (self.tree / f"qa/bench/m{NN}-tests.json").unlink(); self.assertIn("only Mike", self.report("--waive", "go", code=1).stderr); self.wired("report", NN, "--by", "Mike", "--waive", "the bench is away"); self.commit()
        self.assertFalse(self.gate(0)[1]["hardware_verified"]); self.wired("claim", NN, code=1); self.wired("result", NN, "90-W01", "failed", "--by", "course-checker", "--evidence", "dark"); self.commit(); self.gate(1)   # but not for a failure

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
        (self.home / "no-valgrind").touch(); self.bench(code=2); r = self.json(f"qa/bench/m{NN}-tests.json")["runs"]; self.assertEqual((r["plain"]["state"], r["memory checkers"]["state"], r["memory checkers"]["tool_missing"]), ("passed", "no verdict", True))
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
        (self.home / "no-valgrind").touch(); self.bench(code=2); self.assertEqual(self.json(f)["runs"]["memory checkers"]["state"], "failed")      # a tool that is gone now does not undo it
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
        self.ready(); self.edit(f"content/m{NN}/01-idea.md", "better", "new"); self.commit(); main = self.git("rev-parse", "main"); r = self.pipeline("merge", NN, code=1); self.assertIn("out of date", r.stderr); self.assertEqual((self.git("rev-parse", "main"), self.git("rev-parse", "main", at=self.origin)), (main, main))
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
        bad = str(self.dir / "other.git"); self.git("init", "-q", "--bare", bad); write(self.main, {"STATUS.md": "# News\n"}); old = self.git("rev-parse", "main"); real = shutil.which("git")
        self.shim('" $* " == *" commit "*', f"{real} -C {self.main} config remote.origin.pushurl {bad}"); r = self.pipeline("docs", "x", "STATUS.md", code=1); self.assertIn("Nothing was sent", r.stderr); self.assertEqual((self.git("rev-parse", "main"), self.git("for-each-ref", at=bad)), (old, "")); self.assertIn("News", (self.main / "STATUS.md").read_text())
    def test_a_target_that_changes_at_the_last_moment_is_not_used(self):
        """Between the last look and the push itself, main's origin and the user's settings point elsewhere. The commit still goes to the approved place."""
        self.ready(); bad = str(self.dir / "other.git"); self.git("init", "-q", "--bare", bad); real = shutil.which("git"); conf = self.dir / "gitconfig"; calm = conf.read_text(); write(self.main, {"STATUS.md": "# News\n"}); once = self.dir / "once"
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
            write(self.main, {"STATUS.md": "# News\n"}); old = self.git("rev-parse", "main"); self.assertIn("failed (128)", self.pipeline("docs", "x", "STATUS.md", code=1).stderr); self.assertEqual(self.git("rev-parse", "main"), old); self.git("checkout", "-q", "STATUS.md"); (self.dir / "bin/git").unlink()
    def test_a_confirmed_commit_is_never_called_unpublished(self):
        self.ready(); real = shutil.which("git"); arrives = f'{real} "$@"; echo "the connection broke" >&2; exit 1'; main = self.git("rev-parse", "main"); self.shim('" $* " == *" push "*', arrives)
        r = self.pipeline("merge", NN, code=1); sha = self.git("rev-parse", "main", at=self.origin); self.assertNotEqual(sha, main); self.assertEqual(self.git("rev-parse", "main"), main); self.assertIn("PUBLISHED, but the release is NOT finished", r.stderr); self.assertIn(sha, r.stderr); self.assertIn("the connection broke", r.stderr)
        for w in ("NOT PUBLISHED", "NOT CONFIRMED", "merged and pushed"): self.assertNotIn(w, r.all)
        self.assertIn("bring them together", self.pipeline("merge", NN, code=1).stderr); self.assertEqual(self.git("rev-parse", "main", at=self.origin), sha)      # trying again sends nothing
        steps = [l[4:].split() for l in r.stderr.splitlines() if l.startswith("  - ")]; self.assertEqual(len(steps), 3); [self.do(*s) for s in steps]; self.assertEqual(self.git("rev-parse", "main"), sha); self.assertFalse(self.tree.exists())
        write(self.main, {"STATUS.md": "# News\n"}); r = self.pipeline("docs", "news", "STATUS.md", code=1); self.assertIn("PUBLISHED: STATUS.md is on origin/main", r.stderr); self.assertNotIn("NOT PUBLISHED", r.all)
        self.assertNotEqual(self.git("rev-parse", "main"), sha); self.assertEqual(self.git("rev-parse", "main"), self.git("rev-parse", "main", at=self.origin)); self.assertEqual(self.git("status", "--porcelain", "-uall"), f"?? {BASELINE}")
    def test_an_unknown_end_is_not_a_refusal(self):
        """git push fails and the server cannot be asked, whether the commit arrived or not."""
        self.ready(); real = shutil.which("git"); gone = self.dir / "gone"
        for arrives in (False, True):
            with self.subTest(arrives=arrives):
                self.shim(f'" $* " == *" push "* || -e {gone} && " $* " == *" ls-remote "*', f'touch {gone}; [[ " $* " == *" push "* ]] && {real if arrives else "false"} "$@"; echo "no route" >&2; exit 128'); r = self.failed_release("NOT CONFIRMED", "Don't try again before you know"); self.assertNotIn("NOT PUBLISHED", self.pipeline("preflight", NN, code=1).stderr); gone.unlink()
        self.git("fetch", "-q", "origin"); self.git("reset", "-q", "--hard", "origin/main"); write(self.main, {"STATUS.md": "# News\n"}); old = self.git("rev-parse", "main"); r = self.pipeline("docs", "news", "STATUS.md", code=1)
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
    def test_a_claim_in_the_public_status_stops_everything(self):
        self.ready()
        for claim in ("All hardware checks passed.\n", "All hardware **checks** passed.\n", "_All hardware checks passed_\n", "We tested every lab on the wired bench.\n"):
            write(self.tree, {"STATUS.md": claim}); self.commit(); self.blocked("claims that the hardware was checked"); write(self.main, {"STATUS.md": claim}); self.assertIn("claims that the hardware", self.pipeline("docs", "x", "STATUS.md", code=1).stderr); self.git("checkout", "-q", "STATUS.md")
        write(self.main, {"STATUS.md": "# News\n"})
        for claim in ("We tested every lab on the wired bench", "All hardware **checks** passed"): self.assertIn("the commit message", self.pipeline("docs", claim, "STATUS.md", code=1).stderr)
        (self.main / "STATUS.md").write_bytes(b"\xff All hardware checks passed.\n"); r = self.pipeline("docs", "x", "STATUS.md", code=1); self.assertIn("claims that the hardware", r.stderr); self.assertNotIn("Traceback", r.all)
    def test_a_claim_beside_an_excuse_is_never_sent(self):
        """Looks at the pushes themselves, not only at the exit codes. The honest texts at the end show that a push would have been seen."""
        self.ready(); self.shim('" $* " == *" push "*', f'echo "$*" >> {self.dir}/sent; echo refused >&2; exit 1')
        for claim in ("- No open findings\n- All hardware **checks** passed.\n", "Quiz score: **3** of **12**\n\nAll checks on the real hardware passed.\n", "All **hardware\nchecks** passed.\n", "- No lab was tested twice\n- We passed everything on the wired bench.\n",
                      "No open findings but the hardware **checks** passed.\n", "No open findings and\nthe hardware **checks** passed.\n",
                      "Nobody reported any missing pages and the course is hardware-verified.\n", "Nobody reported any missing pages and the course is **hardware-verified**.\n",
                      "The course is not merely **hardware-verified**.\n", "The website is not currently ready and the course is **hardware-verified**.\n",
                      "We did not tally and subsequently tested every lab on the wired bench.\n", "We did not tally and subsequently **tested every lab on the wired bench**.\n", "We did not manually tally and at this stage independently verified the course on the real hardware.\n",
                      "What we did not do was **tested on the wired bench**.\n"):
            with self.subTest(claim):
                write(self.tree, {"STATUS.md": claim}); self.commit(); self.blocked("claims that the hardware was checked"); write(self.main, {"STATUS.md": claim})
                self.assertIn("claims that the hardware was checked", self.pipeline("docs", "x", "STATUS.md", code=1).stderr); self.git("checkout", "-q", "STATUS.md"); self.assertEqual(self.sent(), "")
        for n, honest in enumerate(("- No open findings\n- **3** of 12 hardware\n  **checks** passed.\n", "3 of the 12 **Hardware** checks passed.\n", "3 of the 12\n**Hardware** checks passed.\n", "Nobody reported any missing pages. The course is not yet **hardware-verified**.\n",
                                    "The course is not currently hardware-verified.\n", "The course is not currently **hardware-verified**.\n", "We have not independently tested every lab on the wired bench.\n",
                                    "We have not fully and independently **tested every lab on the wired bench**.\n")):
            with self.subTest(honest):
                write(self.main, {"STATUS.md": honest}); self.assertIn("NOT PUBLISHED", self.pipeline("docs", "x", "STATUS.md", code=1).stderr); self.assertEqual(self.sent().count("\n"), 2 * n + 1); self.git("checkout", "-q", "STATUS.md")
                write(self.tree, {"STATUS.md": honest}); self.commit(); self.assertIn("NOT PUBLISHED", self.pipeline("merge", NN, code=1).stderr); self.assertEqual(self.sent().count("\n"), 2 * n + 2)
    def test_an_honest_status_with_emphasis_goes_out(self):
        self.ready(); write(self.tree, {"STATUS.md": "**3** of 12 hardware **checks** passed. The others have **not** been done.\n"}); self.commit(); self.assertIn("Hardware NOT verified", self.pipeline("merge", NN).stdout)
        write(self.main, {"STATUS.md": "**Not** all hardware **checks** passed.\n"}); self.assertIn("pushed STATUS.md", self.pipeline("docs", "news", "STATUS.md").stdout)
    def test_a_broken_website_is_found_before_the_push(self): self.ready(); write(self.tree, {"site/broken": ""}); self.commit(); main = self.failed_release("the website fails in the merged version"); self.assertEqual(self.git("rev-parse", "main", at=self.origin), main)
    def test_a_failure_after_the_push_is_not_a_finished_release(self):
        self.ready(); (self.dir / "site-fails-on-main").touch(); r = self.pipeline("merge", NN, code=1); self.assertIn("NOT finished", r.stderr); self.assertNotIn("merged and pushed", r.all); self.assertEqual(self.git("rev-parse", "main"), self.git("rev-parse", "main", at=self.origin))
    def test_builds_stay_outside(self): self.assertIn("inside a git checkout", self.script("gate.py", NN, code=1, COURSE_TMP=str(self.main / "tmp")).stderr); self.assertFalse((self.main / "tmp").exists())
    def test_docs(self):
        write(self.main, {"STATUS.md": "# Status\n\nnews\n", "hermes/BACKLOG.json": "{\"items\": []}"}); self.assertIn("only STATUS.md", self.pipeline("docs", "x", "README.md", code=1).stderr); self.assertIn("uncommitted change", self.pipeline("docs", "x", "STATUS.md", code=1).stderr); self.git("checkout", "hermes/BACKLOG.json")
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
