#!/usr/bin/env python3
"""Turn the recorded student runs, blind tests and reviews into qa/summary.json (site) and qa/RESULTS.md (repo)."""
import json, pathlib
q = pathlib.Path(__file__).resolve().parent; load = lambda p: json.load(open(p)) if p.exists() else None
blind = load(q / "blind.json") or {}; after = load(q / "retest.json") or {}; rows = []
for c in sorted((q.parent / "content").glob("m*")):
    nn = c.name[1:]; meta = load(c / "meta.json"); s = load(q / f"students/m{nn}.json"); r = load(q / f"reviews/m{nn}.json")
    if not meta: continue
    b = blind[nn][-1]["score"] if nn in blind else (s or {}).get("baseline", {}).get("score")
    a = after.get(nn, {}).get("score")
    if a is None and s and nn not in ("13", "14", "16"): a = s["quiz"]["score"]   # 13, 14, 16: quiz replaced after the student took it
    rows.append((nn, meta["title"], b, a, bool(s and s["lab_verified"]), len(r["fixed"]) if r else None))
n = len(rows); labs = sum(r[4] for r in rows); both = [(r[2], r[3]) for r in rows if r[2] is not None and r[3] is not None]
mb = sum(x for x, _ in both) / len(both) if both else 0; ma = sum(y for _, y in both) / len(both) if both else 0
f = lambda v: "–" if v is None else str(v)
head = "Each module was written by one AI author, taken by a smaller AI model acting as the student, then corrected by a third that had not written it. Modules 20 and 22 have been through the student but not yet that last correction, and module 23 is unfinished and not on this site."
labs_t = f"The student did {labs} of {n} labs from the lessons and starter code alone, without the solution. Its code was then run again against the real tests."
quiz_t = f"On the {len(both)} final quizzes it took both ways, it averaged {mb:.1f} of 12 before reading a module and {ma:.1f} of 12 after." if both else ""
limit = "This student already knows a lot of networking, so its results show that the material is complete and the labs are doable. They do not show how fast a person will learn. No code has run on a real Raspberry Pi yet: hardware steps were checked with simulated pins and sensor, and output marked “Expected on the Pi” is a prediction."
html = f'<h2>How the course was tested</h2><p>{head} {labs_t} {quiz_t}</p><p><strong>What this does not prove.</strong> {limit}</p><details><summary>Results for each module</summary><div class="scroll"><table><thead><tr><th>Module</th><th>Quiz before</th><th>Quiz after</th><th>Lab passed</th></tr></thead><tbody>' + "".join(f"<tr><td>{r[0]}</td><td>{f(r[2])}</td><td>{f(r[3])}</td><td>{'Yes' if r[4] else 'Not yet'}</td></tr>" for r in rows) + "</tbody></table></div></details>"
json.dump({"html": html}, open(q / "summary.json", "w"), ensure_ascii=False)
(q / "RESULTS.md").write_text(f"# Test results\n\n{head} {labs_t} {quiz_t}\n\n**What this does not prove.** {limit}\n\n| Module | Title | Quiz before (of 12) | Quiz after (of 12) | Lab passed | Groups of fixes by the reviewer |\n|---|---|---|---|---|---|\n" + "".join(f"| {r[0]} | {r[1]} | {f(r[2])} | {f(r[3])} | {'yes' if r[4] else 'no'} | {f(r[5])} |\n" for r in rows))
print(labs_t, quiz_t)
