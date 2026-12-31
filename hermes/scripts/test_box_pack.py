#!/usr/bin/env python3
"""Does `box.py pack` really open the rooms to the student account, and to nobody else?
  python3 hermes/scripts/test_box_pack.py                      test the box.py next to this file
  BOX_PY=/path/to/box.py python3 hermes/scripts/test_box_pack.py    test another version of it

Runs the real pack on an invented course and exam. Works in new folders under $COURSE_TMP and $COURSE_BOX and removes them;
never looks at a real room, exam or pack record, and ignores an inherited COURSE_ROOT. It needs what pack needs (git, g++, and
Valgrind where ASan cannot start) and membership of the group coursebox. The classes named Real* try the access itself, as the
account `student` over ssh; without that account they are skipped, and then only modes and groups have been checked."""
import grp, importlib.util, json, os, pathlib, shutil, stat, subprocess, sys, tempfile, unittest
from unittest import mock

HERE = pathlib.Path(__file__).resolve().parent; REPO = HERE.parents[1]
BOX_PY = pathlib.Path(os.environ.get("BOX_PY", HERE / "box.py")).resolve()
REAL_TMP = pathlib.Path(os.environ.get("COURSE_TMP", pathlib.Path.home() / "course-work/tmp"))
REAL_BOX = pathlib.Path(os.environ.get("COURSE_BOX", "/srv/coursebox"))   # only its name is used: the student can reach nothing outside it
GID = grp.getgrnam("coursebox").gr_gid
SSH = ["ssh", "-i", str(pathlib.Path.home() / ".ssh/coursebox"), "-o", "BatchMode=yes", "-o", "ConnectTimeout=10", "student@localhost"]
NN = "90"; ROOMS = ("blind", "luna", "haiku")

# Every text that must stay out of a room contains PRIVATE. Every text of a lesson or lab contains LESSON.
COURSE = {
    "qa/STUDENT.md": "How to work. LESSON\n",
    "content/m01/meta.json": json.dumps({"number": "01", "title": "Start", "introduces": ["int"]}),
    f"content/m{NN}/01-idea.md": "LESSON one\n",
    f"content/m{NN}/02-next.md": "LESSON two\n", f"content/m{NN}/lab.md": "LESSON lab\n", f"content/m{NN}/tutorial.md": "LESSON tutorial\n",
    f"content/m{NN}/lab-review.md": "PRIVATE walkthrough\n",
    f"content/m{NN}/quiz.json": json.dumps([{"id": 1, "q": "2 + 2?", "options": ["3", "4"], "answer": 1, "why": "PRIVATE"}]),
    "CONTRACT.md": f"M01 nk/base.hpp\nM{NN} nk/late.hpp\n",
    "code/netkit/include/nk/base.hpp": "#pragma once\n",
    "code/netkit/include/nk/late.hpp": "// PRIVATE: this module's lab builds it\n",
    "code/testing/nktest.hpp": "#pragma once\n",
    "code/testing/deep/er/helper.hpp": "#pragma once\n",
    "code/tools/tool.sh": "#!/bin/sh\n",
    "code/cmake/Course.cmake": "# build rules\n",
    "code/check.sh": "#!/bin/sh\n",
    f"code/m{NN}-demo/demos/demo.cpp": "// LESSON\nint main() {}\n",
    f"code/m{NN}-demo/lab/starter/deep/er/lab.hpp": "// LESSON\n",
    f"code/m{NN}-demo/lab/solution/lab.hpp": "// PRIVATE solution\n",
}
EXAM = {
    "task.md": "Write twice(int).\n",
    "starter/answer.hpp": "inline int twice(int) { return 0; }\n",
    "reference/answer.hpp": "inline int twice(int x) { return 2 * x; }   // PRIVATE\n",
    "hidden_test.cpp": '#include "answer.hpp"\nint main() { return twice(21) == 42 ? 0 : 1; }   // PRIVATE\n',
    "notes.md": "PRIVATE\n",
}
TASK = {"task/task.md", "task/answer.hpp", "task/include/nk/base.hpp", "task/testing/nktest.hpp", "task/testing/deep/er/helper.hpp"}
BLIND = TASK | {"quiz_questions.json"}
FULL = BLIND | {"STUDENT.md", "already_know.md", "read/01-idea.md", "read/02-next.md", "read/lab.md", "read/tutorial.md", "code/check.sh", "code/cmake/Course.cmake", "code/tools/tool.sh",
                "code/netkit/include/nk/base.hpp", "code/testing/nktest.hpp", "code/testing/deep/er/helper.hpp",
                f"code/m{NN}-demo/demos/demo.cpp", f"code/m{NN}-demo/lab/starter/deep/er/lab.hpp"}

# Runs as the student. Reads paths, tries each one for real, prints who it is and what the kernel allowed.
PROBE = r"""
import json, os, sys
def can(f):
    try: f(); return True
    except PermissionError: return False
def create(d):
    p = os.path.join(d, "made-by-student"); os.close(os.open(p, os.O_WRONLY | os.O_CREAT | os.O_EXCL)); os.unlink(p)
def show(path):
    with open(path, "rb") as f: f.read()
out = {}
for p, folder in json.loads(sys.argv[1]):
    if folder: out[p] = {"enter": can(lambda: os.stat(p + "/.")), "read": can(lambda: os.listdir(p)), "write": can(lambda: create(p))}
    else: out[p] = {"read": can(lambda: show(p)), "write": can(lambda: os.close(os.open(p, os.O_WRONLY)))}
print(json.dumps({"uid": os.geteuid(), "groups": sorted({os.getegid(), *os.getgroups()}), "access": out}))
"""

def write(root, files):
    for name, text in files.items():
        p = root / name; p.parent.mkdir(parents=True, exist_ok=True); p.write_text(text)
        p.chmod(0o755 if p.suffix == ".sh" else 0o644)
    for p in [root, *root.rglob("*")]:
        if p.is_dir(): p.chmod(0o755)   # what a git checkout has: no setgid bit for copytree to pass on

def as_student(script, *args):
    """Run a Python script as the student. The script travels on stdin: the student cannot read this repository."""
    quoted = " ".join("'" + a.replace("'", "'\\''") + "'" for a in args)
    r = subprocess.run([*SSH, f"python3 - {quoted}"], input=script, capture_output=True, text=True, timeout=120)
    if r.returncode: raise AssertionError(f"the script failed as student: {r.stderr}")
    return r.stdout

def student_answers():
    try: return subprocess.run([*SSH, "true"], capture_output=True, stdin=subprocess.DEVNULL, timeout=30).returncode == 0
    except (OSError, subprocess.TimeoutExpired): return False

class Sandbox:
    """One invented course, exam and COURSE_BOX."""
    def __init__(self):
        REAL_TMP.mkdir(parents=True, exist_ok=True)
        self.dir = pathlib.Path(tempfile.mkdtemp(dir=REAL_TMP, prefix="box-pack-test-"))
        self.box = pathlib.Path(tempfile.mkdtemp(dir=REAL_BOX, prefix="box-pack-test-"))
        os.chown(self.box, -1, GID); self.box.chmod(0o2770)   # as setup.sh makes the real one
        self.course, work = self.dir / "course", self.dir / "work"; self.exam = work / f"exam/m{NN}"; self.room = self.box / f"m{NN}"
        write(self.course, COURSE); write(self.exam, EXAM)
        (self.course / "hermes/scripts").mkdir(parents=True); shutil.copy(BOX_PY, self.course / "hermes/scripts/box.py")
        for name in ("common.py", "evidence.py"): shutil.copy(HERE / name, self.course / "hermes/scripts")
        shutil.copy(REPO / "qa/make_pack.py", self.course / "qa")
        tmp = work / "tmp"; tmp.mkdir()
        if (REAL_TMP / "vg").exists(): (tmp / "vg").symlink_to(REAL_TMP / "vg")   # box.py's unpacked Valgrind, read only
        keep = {k: v for k, v in os.environ.items() if not k.startswith("GIT_")}   # an inherited GIT_DIR would send the commit below to a real repository
        self.env = {**keep, "GIT_CONFIG_GLOBAL": os.devnull, "GIT_CONFIG_SYSTEM": os.devnull,
                    "COURSE_ROOT": str(self.course), "COURSE_WORK": str(work), "COURSE_TMP": str(tmp), "COURSE_BOX": str(self.box)}
        for args in (["init", "-q"], ["add", "."], ["-c", "user.name=test", "-c", "user.email=test@invalid", "commit", "-qm", "course"]):   # pack records the commit it was made from
            subprocess.run(["git", "-C", str(self.course), *args], env=self.env, check=True)

    def pack(self):
        return subprocess.run([sys.executable, str(self.course / "hermes/scripts/box.py"), "pack", NN], env=self.env, capture_output=True, text=True, umask=0o022)

    def load_box(self):
        """box.py as a module, for the failures that only a pretend system call can produce."""
        scripts = str(self.course / "hermes/scripts")
        with mock.patch.dict(os.environ, self.env), mock.patch.object(sys, "path", [scripts, *sys.path]):
            for name in ("common", "evidence"): sys.modules.pop(name, None)
            spec = importlib.util.spec_from_file_location("box_under_test", scripts + "/box.py")
            box = importlib.util.module_from_spec(spec); spec.loader.exec_module(box)
            importlib.import_module("evidence"); return box   # pack imports it when called: it must find this sandbox's copy, with this sandbox's paths

    def output(self):
        return [self.room, *sorted(self.room.rglob("*"))]

    def remove(self):
        shutil.rmtree(self.dir); shutil.rmtree(self.box)

class PackedOnce(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.s = Sandbox(); cls.addClassCleanup(cls.s.remove)
        cls.s.room.mkdir(); os.chown(cls.s.room, -1, GID); cls.s.room.chmod(0o2775)   # a setgid room from an earlier pack
        r = cls.s.pack()
        if r.returncode or "rooms ready" not in r.stdout: raise AssertionError(f"pack failed ({r.returncode}):\n{r.stdout}{r.stderr}")

    def assertAll(self, paths, value, want):
        """value(p) == want(p) for every path; the message lists all paths where it is not."""
        paths = list(paths); self.assertTrue(paths)
        wrong = [f"{p.relative_to(self.s.box)}: {value(p)}, not {want(p)}" for p in paths if value(p) != want(p)]
        if wrong: self.fail(f"{len(wrong)} of {len(paths)} wrong:\n  " + "\n  ".join(wrong))

class ModesAndGroups(PackedOnce):
    """What stat says. That it has the intended effect is tested by RealAccess."""
    def test_the_fixture_can_show_the_bug(self):
        for src in (self.s.course, self.s.exam):
            for p in [src, *src.rglob("*")]:
                self.assertNotEqual(p.stat().st_gid, GID, p)
                if p.is_dir(): self.assertFalse(p.stat().st_mode & stat.S_ISGID, p)

    def test_everything_belongs_to_the_student_group(self):
        self.assertAll(self.s.output(), lambda p: p.lstat().st_gid, lambda p: GID)

    def test_modes(self):
        self.assertAll(self.s.output(), lambda p: oct(stat.S_IMODE(p.lstat().st_mode)),
                       lambda p: oct(0o2770 if p.is_dir() else 0o770 if p.suffix == ".sh" else 0o660))

class Contents(PackedOnce):
    def files(self, who):
        return {str(p.relative_to(self.s.room / who)) for p in (self.s.room / who).rglob("*") if not p.is_dir()}

    def test_exactly_the_intended_files(self):
        self.assertEqual({p.name for p in self.s.room.iterdir()}, set(ROOMS))
        for who, want in (("blind", BLIND), ("luna", FULL), ("haiku", FULL)):
            with self.subTest(room=who): self.assertEqual(self.files(who), want)

    def test_nothing_private_in_any_room_and_no_lesson_for_blind(self):
        files = [p for p in self.s.output() if p.is_file()]; blind = [p for p in files if p.is_relative_to(self.s.room / "blind")]
        self.assertAll(files, lambda p: b"PRIVATE" in p.read_bytes(), lambda p: False)
        self.assertAll(blind, lambda p: b"LESSON" in p.read_bytes(), lambda p: False)

    def test_the_instructions_name_the_files_to_read_in_order(self):
        for who in ROOMS[1:]:
            with self.subTest(room=who):
                text = (self.s.room / who / "STUDENT.md").read_text(); self.assertTrue(text.startswith(COURSE["qa/STUDENT.md"])); names = [l for l in text.splitlines() if l.startswith("/")]
                self.assertEqual(names, [str(self.s.room / who / n) for n in ("already_know.md", "read/01-idea.md", "read/02-next.md", "read/tutorial.md", "read/lab.md")])

    def test_the_task_is_the_starter(self):
        for who in ROOMS:
            with self.subTest(room=who): self.assertEqual((self.s.room / who / "task/answer.hpp").read_text(), EXAM["starter/answer.hpp"])

@unittest.skipUnless(student_answers(), "REAL ACCESS NOT TESTED: no ssh to student@localhost")
class RealAccess(PackedOnce):
    """What the kernel allows a process of the account `student`."""
    def probe(self, paths):
        r = json.loads(as_student(PROBE, json.dumps([(str(p), p.is_dir()) for p in paths])))
        self.assertNotEqual(r["uid"], os.geteuid()); self.assertIn(GID, r["groups"]); return r

    def test_student_can_use_every_file_and_folder(self):
        access = self.probe(self.s.output())["access"]
        self.assertAll(self.s.output(), lambda p: access[str(p)], lambda p: dict.fromkeys(access[str(p)], True))

    def test_student_edits_the_answer(self):
        edit = "import sys\nfor p in sys.argv[1:]:\n    with open(p, 'a') as f: f.write('// edited by the student\\n')\n"
        answers = [self.s.room / who / "task/answer.hpp" for who in ROOMS]
        as_student(edit, *map(str, answers))
        self.assertAll(answers, lambda p: p.read_text(), lambda p: EXAM["starter/answer.hpp"] + "// edited by the student\n")

@unittest.skipUnless(student_answers(), "REAL ACCESS NOT TESTED: no ssh to student@localhost")
class RealOutsider(PackedOnce):
    """An outsider is neither the owner nor in the group. No such account can be used here, so the packed files change instead:
    they get our own private group, their modes stay, and to them the student is now an outsider. Deepest level first, so that
    each object is refused by its own mode and not by a closed folder above it."""
    def test_outsider_is_refused_everywhere(self):
        private = os.getegid(); levels = {}
        for p in self.s.output(): levels.setdefault(len(p.parts), []).append(p)
        for depth in sorted(levels, reverse=True):
            before = {p: stat.S_IMODE(p.stat().st_mode) for p in levels[depth]}
            for p in levels[depth]: os.chown(p, -1, private)
            self.assertEqual(before, {p: stat.S_IMODE(p.stat().st_mode) for p in levels[depth]})
            r = json.loads(as_student(PROBE, json.dumps([(str(p), p.is_dir()) for p in levels[depth]])))
            self.assertNotIn(private, r["groups"])
            self.assertAll(levels[depth], lambda p: r["access"][str(p)], lambda p: dict.fromkeys(r["access"][str(p)], False))

class Failures(unittest.TestCase):
    """If a room cannot be opened to the student, pack must not say that it is ready."""
    def setUp(self):
        self.s = Sandbox(); self.addCleanup(self.s.remove)

    @unittest.skipUnless(student_answers(), "no ssh to student@localhost")
    def test_room_that_belongs_to_someone_else(self):
        as_student("import os, sys\nos.umask(0o002); os.mkdir(sys.argv[1])\n", str(self.s.room))   # we may write in it, but not chmod it
        r = self.s.pack()
        self.assertEqual(r.returncode, 2, r.stdout + r.stderr); self.assertNotIn("rooms ready", r.stdout)
        self.assertIn(str(self.s.room), r.stderr); self.assertEqual(list(self.s.room.iterdir()), [])

    def packed_with(self, **fake):
        box = self.s.load_box(); said = []
        with mock.patch.object(box, "exam_check"), mock.patch.multiple(os, **fake), mock.patch("builtins.print", lambda *a, **k: said.append(a)):
            with self.assertRaises(box.ToolError): box.pack(NN)
        self.assertEqual(said, [])

    def test_group_change_refused(self):
        def refuse(*a, **k): raise PermissionError(1, "Operation not permitted")
        self.packed_with(fchown=refuse, chown=refuse)

    def test_group_change_without_effect(self):
        self.packed_with(fchown=lambda *a, **k: None, chown=lambda *a, **k: None)

    def test_mode_change_without_effect(self):   # chmod drops setgid without an error when the caller is not in the group
        real = os.fchmod
        self.packed_with(fchmod=lambda fd, mode: real(fd, mode & 0o777))

    def test_no_student_group(self):
        box = self.s.load_box()
        with mock.patch.object(box, "exam_check"), mock.patch.object(grp, "getgrnam", side_effect=KeyError("coursebox")):
            with self.assertRaises(box.ToolError): box.pack(NN)

    def test_a_link_is_not_followed(self):
        box = self.s.load_box(); outside = self.s.dir / "outside"; outside.write_text("x"); outside.chmod(0o600)
        self.s.room.mkdir(); link = self.s.room / "link"; link.symlink_to(outside)
        with self.assertRaises(box.ToolError): box.share(link)
        self.assertEqual((outside.stat().st_gid != GID, stat.S_IMODE(outside.stat().st_mode)), (True, 0o600))

if __name__ == "__main__": unittest.main(verbosity=2)
