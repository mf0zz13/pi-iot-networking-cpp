#!/usr/bin/env python3
"""collect.py NN…  save student answers, report and scores from /tmp/packs into qa/."""
import json, sys, pathlib, subprocess
sys.path.insert(0, str(pathlib.Path(__file__).parent)); from grade import grade
q = pathlib.Path(__file__).resolve().parent; TMP = pathlib.Path(__import__("os").environ.get("COURSE_TMP", "/tmp"))
if "--blind" in sys.argv:   # blind scores for quizzes rewritten by the reviewer
    out = q / "blind.json"; d = json.load(open(out)) if out.exists() else {}
    for nn in [a for a in sys.argv[1:] if a.isdigit()]:
        g = grade(nn, TMP / f"packs/quiz-only/answers-m{nn}.json"); d.setdefault(nn, []).append({"score": g["score"], "kinds": g["kinds"], "wrong": g["wrong"]}); print(nn, "blind", g["score"], g["kinds"], "wrong", g["wrong"])
    json.dump(d, open(out, "w"), indent=1); sys.exit()
for nn in sys.argv[1:]:
    p = TMP / f"packs/m{nn}"; r = {"quiz": grade(nn, p / "answers.json"), "report": json.load(open(p / "student_report.json"))}
    b = TMP / f"packs/quiz-only/answers-m{nn}.json"
    if b.exists(): r["baseline"] = grade(nn, b)
    # do not take the student's word for the lab: put its starter folder into a clean copy of the real course and run the real tests
    src = next((q.parent / "code").glob(f"m{nn}-*")); work = TMP / f"verify-m{nn}"; subprocess.run(["rm", "-rf", str(work)]); work.mkdir()
    for d in ("cmake", "testing", "tools", "netkit", "check.sh", src.name): subprocess.run(["cp", "-r", str(q.parent / "code" / d), str(work)])
    subprocess.run(["rm", "-rf", str(work / src.name / "lab/starter")]); subprocess.run(["cp", "-r", str(p / "code" / src.name / "lab/starter"), str(work / src.name / "lab/")])
    t = subprocess.run([str(work / "check.sh"), nn], env={"PATH": "/usr/bin:/bin:/usr/sbin:/usr/local/bin", "HOME": str(pathlib.Path.home()), "BUILD_ROOT": str(TMP / f"build-verify-{nn}")}, capture_output=True, text=True)
    r["lab_verified"] = t.returncode == 0
    json.dump(r, open(q / f"students/m{nn}.json", "w"), indent=1)
    print(nn, "before", (r.get("baseline") or {}).get("score"), "after", r["quiz"]["score"], "wrong", r["quiz"]["wrong"], "lab", r["lab_verified"])
