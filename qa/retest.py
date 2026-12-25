#!/usr/bin/env python3
"""retest.py NN…  grade the reader's answers to the final quizzes."""
import json, sys, pathlib
sys.path.insert(0, str(pathlib.Path(__file__).parent)); from grade import grade
out = pathlib.Path(__file__).parent / "retest.json"; d = json.load(open(out)) if out.exists() else {}
for nn in sys.argv[1:]:
    d[nn] = grade(nn, pathlib.Path(__import__("os").environ.get("COURSE_TMP", "/tmp")) / f"packs/reread/answers-m{nn}.json"); print(nn, d[nn]["score"], "wrong", d[nn]["wrong"])
json.dump(d, open(out, "w"), indent=1)
