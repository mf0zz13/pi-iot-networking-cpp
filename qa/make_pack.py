#!/usr/bin/env python3
"""Build a sealed student pack: lessons, tutorial, lab and starter only.
No solution, no lab walkthrough, no quiz answers, and netkit only as far as earlier modules built it.
A visual becomes its description in words: the lesson must be complete without the picture, and here that is tested."""
import json, re, shutil, sys, pathlib
root = pathlib.Path(__file__).resolve().parent.parent
TMP = pathlib.Path(__import__("os").environ.get("COURSE_TMP", "/tmp"))
nn = sys.argv[1]; out = pathlib.Path(sys.argv[2] if len(sys.argv) > 2 else TMP / f"packs/m{nn}")
shutil.rmtree(out, ignore_errors=True); (out / "code/netkit/include/nk").mkdir(parents=True)
c = root / f"content/m{nn}"
(out / "read").mkdir()
for f in sorted(c.glob("*.md")):
    if f.name != "lab-review.md": shutil.copy(f, out / "read")
    if f.name != "lab-review.md" and re.search(r"^ *(```|~~~)[`~]*[ \t]*visual\b", f.read_text(), re.M | re.I):
        sys.path.insert(0, str(root / "site")); import embed
        try: (out / "read" / f.name).write_text(embed.in_words(f.read_text()))
        except embed.Wrong as e: sys.exit(f"{f.name}: {e}")
know = ["# What you already learned in earlier modules", "Don't report these as undefined or untaught.", ""]
for e in sorted((root / "content").glob("m*")):
    if e.name[1:] < nn and (e / "meta.json").exists():
        m = json.load(open(e / "meta.json")); know.append(f"- **{m['number']} {m['title']}**: " + "; ".join(m["introduces"]))
    elif e.name[1:] < nn:
        r = re.search(rf"^\*\*{e.name[1:]} .*?INTRODUCES: (.*?) LAB:", (root / "SYLLABUS.md").read_text(), re.M); know.append(f"- **{e.name[1:]}**: {r.group(1) if r else ''}")
(out / "already_know.md").write_text("\n".join(know) + "\n- Library headers under code/netkit/include/nk were built in earlier modules; reading them is fine.\n")
quiz = json.load(open(c / "quiz.json"))
quiz = quiz["questions"] if isinstance(quiz, dict) else quiz
json.dump([{k: q[k] for k in ("id", "q", "options")} for q in quiz], open(out / "quiz_questions.json", "w"), indent=1)
q0 = out.parent / "quiz-only"; q0.mkdir(exist_ok=True); shutil.copy(out / "quiz_questions.json", q0 / f"m{nn}.json")
for m, h in re.findall(r"^M(\d\d) (nk/\S+\.hpp)", (root / "CONTRACT.md").read_text(), re.M):
    if m < nn: shutil.copy(root / "code/netkit/include" / h, out / "code/netkit/include" / h)
for d in ("cmake", "testing", "tools"):
    if (root / "code" / d).exists(): shutil.copytree(root / "code" / d, out / "code" / d)
shutil.copy(root / "code/check.sh", out / "code")
src = next((root / "code").glob(f"m{nn}-*"))
shutil.copytree(src, out / "code" / src.name, ignore=shutil.ignore_patterns("solution", "build", "*.o"))
# demos that use the library piece this module builds cannot compile in the pack: keep them readable, out of the build
have = {str(h.relative_to(out / "code/netkit/include")) for h in (out / "code/netkit/include").rglob("*.hpp")}
for sub in ("demos", "tutorial"):
    for f in list((out / "code" / src.name / sub).glob("*.cpp")):
        t = f.read_text() + "".join(h.read_text() for h in f.parent.glob("*.hpp"))
        if set(re.findall(r'#include [<"](nk/[^>"]+)', t)) - have:
            (out / "code/demos-to-read").mkdir(exist_ok=True); f.rename(out / "code/demos-to-read" / f.name)
print(out)
