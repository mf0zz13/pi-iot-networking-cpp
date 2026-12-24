#!/usr/bin/env python3
"""collect.py NN…  save student answers, report and scores from /tmp/packs into qa/."""
import json, sys, pathlib, subprocess
sys.path.insert(0, str(pathlib.Path(__file__).parent)); from grade import grade
q = pathlib.Path(__file__).resolve().parent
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
