#!/usr/bin/env python3
"""The gate: facts a script can check, so that no model has to be believed.
  gate.py NN            build gate: files, builds, tests, memory checkers, leftovers, secrets
  gate.py NN --ready    also: student results, findings, bench run. Needed before a merge.
Writes qa/gates/mNN.json. Exit code 0 means every check passed."""
import datetime, os, re, sys
import findings
from common import ROOT, STUDENTS, TMP, load, module_dir, run, save
nn = sys.argv[1]; ready = "--ready" in sys.argv; checks = []
def check(name, ok, detail=""): checks.append({"check": name, "ok": bool(ok), "detail": "" if ok else str(detail)[-700:]})
content = ROOT / f"content/m{nn}"; code = module_dir(nn)

r = run([sys.executable, ROOT / "qa/lint.py", "--run", nn]); check("files, starter fails, solution passes", r.returncode == 0, r.stdout + r.stderr)
r = run([ROOT / "code/check.sh", nn, "solution"], env={**os.environ, "SAN": "1", "BUILD_ROOT": str(TMP / f"build-san-{nn}")}); check("solution under the memory checkers", r.returncode == 0, r.stdout + r.stderr)
r = run(["git", "-C", ROOT, "status", "--porcelain", "--untracked-files=all"]); mine = (f"content/m{nn}/", f"code/{code.name}/", "qa/", "code/netkit/", "STATUS.md", "SYLLABUS.md", "CONTRACT.md", "research/")
stray = [l[3:] for l in r.stdout.splitlines() if not l[3:].strip('"').startswith(mine)]; check("no files outside this module", not stray, ", ".join(stray[:12]))
tracked = run(["git", "-C", ROOT, "ls-files", "-co", "--exclude-standard"]).stdout.splitlines()
binary = [f for f in tracked if (ROOT / f).is_file() and (ROOT / f).open("rb").read(4) == b"\x7fELF"]; check("no compiled programs in git", not binary, binary)
secret = re.compile(r"-----BEGIN [A-Z ]*PRIVATE KEY-----\s*\n[A-Za-z0-9+/]{40}|sk-(ant|proj)-[A-Za-z0-9_-]{20}|gh[pousr]_[A-Za-z0-9]{30}|github_pat_[A-Za-z0-9_]{30}")
leaks = [f for f in tracked if (ROOT / f).is_file() and (ROOT / f).stat().st_size < 2_000_000 and secret.search((ROOT / f).read_text(errors="ignore"))]; check("no private keys or tokens", not leaks, leaks)
text = {p.name: p.read_text() for p in content.glob("*.md")}
unfinished = [n for n, t in text.items() if re.search(r"\b(TBD|FIXME|XXX|lorem ipsum)\b", t)]; check("no unfinished text", not unfinished, unfinished)

if ready:
    s = {w: load(ROOT / f"qa/students/m{nn}-{w}.json") or {} for w in ("blind", *STUDENTS)}; q = lambda w: ((s[w].get("quiz") or {}).get("score", -1))
    for w in STUDENTS:
        check(f"student {w}: lab passed", s[w].get("lab_verified"), "see qa/students"); check(f"student {w}: quiz 10 of 12 or better", q(w) >= 10, f"scored {q(w)}")
    check("a student passed the new task", any(s[w].get("transfer_passed") for w in STUDENTS), "neither did")
    check("blind quiz 6 of 12 or less", 0 <= q("blind") <= 6, f"scored {q('blind')}")
    bad, items = findings.check(nn); check("findings file is valid", not bad, "; ".join(bad))
    left = [f["id"] for f in items if f.get("status") != "closed" and f.get("severity") in ("blocker", "major")]; check("no open blocker or major finding", not bad and not left, ", ".join(left))
    b = load(ROOT / f"qa/bench/m{nn}.json") or {}; check("ran on the bench Pi", b.get("verdict") in ("passed", "passed with notes", "waived by Mike"), b.get("verdict", "no bench result"))
ok = all(c["ok"] for c in checks)
save(ROOT / f"qa/gates/m{nn}.json", {"module": nn, "gate": "ready" if ready else "build", "passed": ok, "when": datetime.datetime.now().astimezone().isoformat(timespec="seconds"), "machine": " ".join(os.uname()[i] for i in (0, 2, 4)), "checks": checks})
for c in checks: print("ok  " if c["ok"] else "FAIL", c["check"], ("- " + c["detail"].replace("\n", " ")[:300]) if not c["ok"] else "")
print(f"module {nn}: {'PASSED' if ok else 'NOT PASSED'}"); sys.exit(0 if ok else 1)
