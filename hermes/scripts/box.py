#!/usr/bin/env python3
"""The student's sealed room.
  box.py exam-check NN   is the hidden task fair? (reference passes, starter fails)
  box.py pack NN         fill the rooms: blind (quiz + task, no lessons), luna and haiku (lessons, lab, quiz, task)
  box.py grade NN        run each student's own code against the real tests; writes qa/students/mNN-<who>.json"""
import json, os, shutil, sys
from common import BOX, EXAM, ROOT, STUDENTS, TMP, load, module_dir, run, save
sys.path.insert(0, str(ROOT / "qa"))

def compile_task(nn, answer, tag):
    exam, exe = EXAM / f"m{nn}", TMP / f"exam-{nn}-{tag}"
    r = run(["g++", "-std=c++20", "-O1", "-g", "-fsanitize=address,undefined", "-Wall", "-I", answer.parent, "-I", ROOT / "code/netkit/include",
             "-I", ROOT / "code/testing", exam / "hidden_test.cpp", "-o", exe, "-pthread", "-lssl", "-lcrypto"], timeout=900)
    if r.returncode: return False, "does not compile: " + r.stderr[-600:]
    r = run([exe], timeout=120, env={**os.environ, "NK_SIM": "1"}); return r.returncode == 0, (r.stdout + r.stderr)[-600:]

def exam_check(nn):
    exam = EXAM / f"m{nn}"; need = ("task.md", "starter/answer.hpp", "reference/answer.hpp", "hidden_test.cpp")
    missing = [n for n in need if not (exam / n).exists()]
    if missing: sys.exit(f"missing in {exam}: {', '.join(missing)}")
    good, why = compile_task(nn, exam / "reference/answer.hpp", "reference"); easy, _ = compile_task(nn, exam / "starter/answer.hpp", "starter")
    if not good: sys.exit("the reference answer fails its own test: " + why)
    if easy: sys.exit("the unchanged starter already passes: the test checks nothing")
    print(f"module {nn}: hidden task is fair")

def share(folder):
    """Let the student account write here (the folder's group is coursebox)."""
    for p in [folder, *folder.rglob("*")]: p.chmod(0o2770 if p.is_dir() else (0o770 if p.stat().st_mode & 0o100 else 0o660))

def pack(nn):
    import evidence; exam_check(nn); evidence.unseal(nn); room = BOX / f"m{nn}"; exam = EXAM / f"m{nn}"
    for who in STUDENTS:
        r = run([sys.executable, ROOT / "qa/make_pack.py", nn, TMP / f"pack-{nn}-{who}/pack"])
        if r.returncode: sys.exit(r.stderr)
    for who in ("blind", *STUDENTS):
        dst = room / who; shutil.rmtree(dst, ignore_errors=True); dst.mkdir(parents=True)
        src = TMP / f"pack-{nn}-{STUDENTS[0] if who == 'blind' else who}/pack"
        if who == "blind": shutil.copy(src / "quiz_questions.json", dst)
        else: shutil.copytree(src, dst, dirs_exist_ok=True); shutil.copy(ROOT / "qa/STUDENT.md", dst)
        (dst / "task").mkdir(); shutil.copy(exam / "task.md", dst / "task"); shutil.copy(exam / "starter/answer.hpp", dst / "task")
        for part, to in (("netkit/include", "task/include"), ("testing", "task/testing")): shutil.copytree(src / "code" / part, dst / to)
        share(dst)
    print(f"module {nn}: rooms ready in {room}")
    evidence.seal(nn, room)   # from here on a result can say which version it belongs to

def lab(nn, folder):
    """Put the student's starter into a clean copy of the course and run the real tests."""
    src, work = module_dir(nn), TMP / f"verify-{nn}-{folder.name}"; shutil.rmtree(work, ignore_errors=True); work.mkdir(parents=True)
    for d in ("cmake", "testing", "tools", "netkit", src.name): shutil.copytree(ROOT / "code" / d, work / d, ignore=shutil.ignore_patterns("build"))
    shutil.copy(ROOT / "code/check.sh", work); mine = folder / "code" / src.name / "lab/starter"
    if not mine.exists(): return False
    shutil.rmtree(work / src.name / "lab/starter"); shutil.copytree(mine, work / src.name / "lab/starter")
    return run([work / "check.sh", nn], env={**os.environ, "BUILD_ROOT": str(TMP / f"build-{work.name}"), "NK_SIM": "1"}).returncode == 0

def grade(nn):
    from grade import grade as quiz
    for who in ("blind", *STUDENTS):
        import evidence; evidence.check_rooms(nn)   # stops, without a verdict, if the rooms hold another version
        folder = BOX / f"m{nn}" / who; out = {"student": who, "module": nn}; ans = folder / "answers.json"
        try: out["quiz"] = quiz(nn, ans)
        except Exception as e: out["quiz"] = None; out["quiz_problem"] = str(e)
        ok, why = compile_task(nn, folder / "task/answer.hpp", who); out["transfer_passed"] = ok
        if not ok: out["transfer_output"] = why
        if who != "blind": out["lab_verified"] = lab(nn, folder); out["report"] = load(folder / "student_report.json")
        evidence.stamp(nn, who, out); save(ROOT / f"qa/students/m{nn}-{who}.json", out); word = lambda v: "not handed in" if v is None else "passed" if v else "failed"
        print(f"{nn} {who:6} quiz {(out['quiz'] or {}).get('score', 'none')}/12  new task {word(out['transfer_passed'])}" + ("" if who == "blind" else f"  lab {word(out['lab_verified'])}"))

if __name__ == "__main__":
    if len(sys.argv) != 3 or sys.argv[1] not in ("exam-check", "pack", "grade"): sys.exit(__doc__)
    {"exam-check": exam_check, "pack": pack, "grade": grade}[sys.argv[1]](sys.argv[2])
