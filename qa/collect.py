#!/usr/bin/env python3
"""collect.py NN…  save student answers, report and scores from /tmp/packs into qa/."""
import json, sys, pathlib, subprocess
sys.path.insert(0, str(pathlib.Path(__file__).parent)); from grade import grade
q = pathlib.Path(__file__).resolve().parent
if "--blind" in sys.argv:   # blind scores for quizzes rewritten by the reviewer
    out = q / "blind.json"; d = json.load(open(out)) if out.exists() else {}
    for nn in [a for a in sys.argv[1:] if a.isdigit()]:
        g = grade(nn, f"/tmp/packs/quiz-only/answers-m{nn}.json"); d.setdefault(nn, []).append({"score": g["score"], "kinds": g["kinds"], "wrong": g["wrong"]}); print(nn, "blind", g["score"], g["kinds"], "wrong", g["wrong"])
    json.dump(d, open(out, "w"), indent=1); sys.exit()
for nn in sys.argv[1:]:
    p = pathlib.Path(f"/tmp/packs/m{nn}"); r = {"quiz": grade(nn, p / "answers.json"), "report": json.load(open(p / "student_report.json"))}
    b = pathlib.Path(f"/tmp/packs/quiz-only/answers-m{nn}.json")
    if b.exists(): r["baseline"] = grade(nn, b)
    # do not take the student's word for the lab: run its code against the course's own tests
    src = next((q.parent / "code").glob(f"m{nn}-*")); dst = p / "code" / src.name
    subprocess.run(["cp", "-r", str(src / "lab/tests"), str(dst / "lab/")]); t = subprocess.run([str(p / "code/check.sh"), nn], env={"PATH": "/usr/bin:/bin:/usr/sbin:/usr/local/bin", "HOME": "/root", "BUILD_ROOT": f"/tmp/build-verify-{nn}"}, capture_output=True, text=True)
    r["lab_verified"] = t.returncode == 0
    json.dump(r, open(q / f"students/m{nn}.json", "w"), indent=1)
    print(nn, "before", (r.get("baseline") or {}).get("score"), "after", r["quiz"]["score"], "wrong", r["quiz"]["wrong"], "lab", r["lab_verified"])
