#!/usr/bin/env python3
"""Mechanical checks for finished modules: lint.py [--run] [NN ...]. --run also builds and tests the labs."""
import json, os, re, subprocess, sys, pathlib
root = pathlib.Path(__file__).resolve().parent.parent
run = "--run" in sys.argv; want = [a for a in sys.argv[1:] if a.isdigit()] or [p.name[1:] for p in sorted((root / "content").glob("m*"))]
LABELS = ("Key term — ", "Pi 4B limit:", "Common mistake:", "Coming from C#:", "On the bench:", "Safety:")
hdr = {}
for m, h in re.findall(r"^M(\d\d) (nk/\S+\.hpp)", (root / "CONTRACT.md").read_text(), re.M): hdr.setdefault(m, []).append(h)
total_bad = 0
for nn in want:
    bad = []; c = root / f"content/m{nn}"; code = next((root / "code").glob(f"m{nn}-*"), None)
    def need(ok, msg):
        if not ok: bad.append(msg)
    words = 0
    try: meta = json.load(open(c / "meta.json"))
    except Exception as e: print(nn, "meta.json", e); total_bad += 1; continue
    files = [l["file"] for l in meta["lessons"]] + ["tutorial.md", "lab.md", "lab-review.md"]
    for f in files:
        p = c / f
        if not p.exists(): bad.append(f"missing {f}"); continue
        t = p.read_text(); prose = re.sub(r"```.*?```", "", t, flags=re.S); words += len(prose.split())
        need(t.count("```") % 2 == 0, f"{f}: unbalanced code fence"); need(t.count("<details>") == t.count("</details>"), f"{f}: details")
        for l in re.findall(r"^> \*\*([^*]+)\*\*", prose, re.M): need(l.startswith(LABELS), f"{f}: odd callout '{l[:40]}'")
        for d in re.findall(r"```text\n(.*?)```", t, re.S):
            w = max((len(x) for x in d.splitlines()), default=0)
            if w > 160: bad.append(f"{f}: text block {w} columns wide")
    for l in meta["lessons"]:
        if l.get("demo"): need((root / l["demo"]).exists(), f"demo missing {l['demo']}")
    quiz = json.load(open(c / "quiz.json")); quiz = quiz["questions"] if isinstance(quiz, dict) else quiz
    need(len(quiz) == 12, f"quiz has {len(quiz)}"); kinds = [q["kind"] for q in quiz]
    for k in ("concept", "applied", "course"): need(kinds.count(k) == 4, f"quiz {k}: {kinds.count(k)}")
    for q in quiz: need(0 <= q["answer"] < len(q["options"]) and q["explain"], f"quiz {q['id']}")
    ans = [q["answer"] for q in quiz]; need(max(ans.count(a) for a in set(ans)) <= 5, f"answers clustered {ans}")
    mins = sum(l["minutes"] for l in meta["lessons"]) + meta["tutorial"]["minutes"] + meta["lab"]["minutes"] + meta["review"]["minutes"]
    need(abs(mins / 60 - meta["hours"]) <= 0.8, f"minutes {mins} vs {meta['hours']}h")
    need(code is not None, "no code dir")
    if code:
        for h in hdr.get(nn, []):
            s = code / "lab/solution/include" / h; k = root / "code/netkit/include" / h
            need(s.exists() and s.read_bytes() == k.read_bytes(), f"solution {h} differs from netkit")
        if run:
            env = dict(os.environ, BUILD_ROOT=os.environ.get("COURSE_TMP", "/tmp") + f"/build-lint-{nn}")
            for lab, exp in (("starter", False), ("solution", True)):
                r = subprocess.run([str(root / "code/check.sh"), nn, lab], env=env, capture_output=True, text=True, timeout=1500)
                out = r.stdout + r.stderr
                need("BUILD FAILED" not in out, f"{lab} does not build"); need((r.returncode == 0) == exp, f"{lab} exit {r.returncode}")
                need("warning:" not in out, f"{lab} has warnings")
    total_bad += len(bad)
    print(f"m{nn} {'OK ' if not bad else 'BAD'} {words:6d} words {mins/60:4.1f}h lessons {len(meta['lessons'])}" + "".join("\n     - " + b for b in bad))
sys.exit(1 if total_bad else 0)
