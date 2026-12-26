#!/usr/bin/env python3
"""The gate: facts a script can check, so that no model has to be believed.
  gate.py NN            build gate: files, builds, tests, memory checkers, leftovers, secrets
  gate.py NN --ready    also: student results, findings, bench Pi. Needed before a merge.
Writes qa/gates/mNN.json, with the version it is about. Every check has a state:
  ok | failed | missing (no result) | stale (a result for another version) | no verdict (a tool, a connection or a student's
  model stopped half-way: neither passed nor failed) | deferred (waits for the wired bench: not passed, but no reason to hold a release)
Exit code 0: software ready (ok and deferred only). 1: something failed. 2: nothing failed, but evidence is not there.
"hardware_verified" is a separate answer. It is true only if nothing is deferred either."""
import os, re, sys
import evidence, findings, wired
from common import ROOT, STUDENTS, TMP, load, module_dir, run, save
nn = sys.argv[1]; ready = "--ready" in sys.argv; checks = []
def check(name, ok, detail="", state=None):
    state = state or ("ok" if ok else "failed"); checks.append({"check": name, "ok": state == "ok", "state": state, "detail": "" if state == "ok" else str(detail)[-700:]})
def ran(name, r): state, why = evidence.outcome(r); check(name, state == "passed", why, None if state in ("passed", "failed") else state)
def listed(name, r, hits):
    """For checks that rest on a list from git. Without the list there is no answer, and an empty one would look clean."""
    if r.returncode: check(name, False, f"git failed ({r.returncode}): {r.stderr.strip()}", "no verdict")
    else: check(name, not hits, ", ".join(hits[:12]))
def git_status(): return run(["git", "-C", ROOT, "status", "--porcelain", "--untracked-files=all"])
def head(): return evidence.git("rev-parse", "HEAD").strip()
content = ROOT / f"content/m{nn}"; code = module_dir(nn); revision = head(); source = evidence.fingerprint(nn); mygate = f"qa/gates/m{nn}.json"   # revision: before the first check, so that a later commit cannot pass for the checked one

ran("files, starter fails, solution passes", run([sys.executable, ROOT / "qa/lint.py", "--run", nn]))
ran("solution under the memory checkers", run([ROOT / "code/check.sh", nn, "solution"], env={**os.environ, "SAN": "1", "BUILD_ROOT": str(TMP / f"build-san-{nn}")}))
r = git_status(); mine = (f"content/m{nn}/", f"code/{code.name}/", "qa/", "code/netkit/", "STATUS.md", "SYLLABUS.md", "CONTRACT.md", "research/")
stray = [l[3:] for l in r.stdout.splitlines() if not l[3:].strip('"').startswith(mine)]; listed("no files outside this module", r, stray)
files = run(["git", "-C", ROOT, "ls-files", "-co", "--exclude-standard"]); tracked = files.stdout.splitlines()
binary = [f for f in tracked if (ROOT / f).is_file() and (ROOT / f).open("rb").read(4) == b"\x7fELF"]; listed("no compiled programs in git", files, binary)
secret = re.compile(r"-----BEGIN [A-Z ]*PRIVATE KEY-----\s*\n[A-Za-z0-9+/]{40}|sk-(ant|proj)-[A-Za-z0-9_-]{20}|gh[pousr]_[A-Za-z0-9]{30}|github_pat_[A-Za-z0-9_]{30}")
leaks = [f for f in tracked if (ROOT / f).is_file() and (ROOT / f).stat().st_size < 2_000_000 and secret.search((ROOT / f).read_text(errors="ignore"))]; listed("no private keys or tokens", files, leaks)
text = {p.name: p.read_text() for p in content.glob("*.md")}
unfinished = [n for n, t in text.items() if re.search(r"\b(TBD|FIXME|XXX|lorem ipsum)\b", t)]; check("no unfinished text", not unfinished, unfinished)

if ready:
    dirty = lambda r: [l[3:] for l in r.stdout.splitlines() if l[3:] != mygate]; listed("everything is committed", r, dirty(r))
    used = [*(f"qa/students/m{nn}-{w}.json" for w in evidence.ROOMS), f"qa/findings/m{nn}.json", f"qa/bench/m{nn}.json", f"qa/bench/m{nn}-tests.json", f"qa/wired/m{nn}.json"]
    loose = [f for f in used if (ROOT / f).exists() and run(["git", "-C", ROOT, "show", f"{revision}:{f}"]).stdout != (ROOT / f).read_text()]; check("the evidence is in the commit", not loose, ", ".join(loose))   # git status is silent about ignored files
    s = {w: load(ROOT / f"qa/students/m{nn}-{w}.json") or {} for w in evidence.ROOMS}; other = {w: evidence.problem(nn, w, s[w]) for w in s}   # other: belongs to another student or version, or to none
    def student(name, w, value, ok, detail):
        if other[w]: check(name, False, other[w][1], other[w][0])
        elif value is None: check(name, False, "nothing was handed in: a stopped model or an unfinished card, not a wrong answer. pipeline.py status shows which", "no verdict")
        else: check(name, ok, detail)
    q = lambda w: (s[w].get("quiz") or {}).get("score")
    for w in STUDENTS:
        student(f"student {w}: lab passed", w, s[w].get("lab_verified"), s[w].get("lab_verified"), "see qa/students"); student(f"student {w}: quiz 10 of 12 or better", w, q(w), (q(w) or 0) >= 10, f"scored {q(w)}")
    solved = [w for w in STUDENTS if not other[w] and s[w].get("transfer_passed")]; unsure = [w for w in STUDENTS if other[w] or s[w].get("transfer_passed") is None]
    if solved or not unsure: check("a student passed the new task", solved, "neither did")
    else: student("a student passed the new task", unsure[0], None, False, "")
    student("blind quiz 6 of 12 or less", "blind", q("blind"), 0 <= (q("blind") or 0) <= 6, f"scored {q('blind')}")
    bad, items = findings.check(nn); check("findings file is valid", not bad, "; ".join(bad))
    left = [f["id"] for f in items if f.get("status") != "closed" and f.get("severity") in ("blocker", "major")]; check("no open blocker or major finding", not bad and not left, ", ".join(left))
    for name, state, detail in wired.assess(nn): check(name, state == "ok", detail, state)
    false = [] if all(c["ok"] for c in checks) and not any(wired.unproven(m) for m in wired.modules()) else wired.claims(); check("no text claims that the hardware was checked", not false, "; ".join(false))
    end = git_status(); listed("everything is still committed at the end", end, dirty(end))
check("nothing changed while the gate ran", (evidence.fingerprint(nn), head()) == (source, revision), f"started at {revision[:10]}, ended at {head()[:10]}: run it again")
states = {c["state"] for c in checks}; ok = states <= {"ok", "deferred"}; proven = ready and states == {"ok"}
save(ROOT / mygate, {"module": nn, "gate": "ready" if ready else "build", "passed": ok, "hardware_verified": proven, "revision": revision, "source": source, "when": evidence.now(), "machine": " ".join(os.uname()[i] for i in (0, 2, 4)), "checks": checks})
for c in checks: print({"ok": "ok  ", "deferred": "WAIT"}.get(c["state"], "FAIL"), c["check"], f"- {c['state']}: {c['detail'][:300]}".replace("\n", " ") if not c["ok"] else "")
print(f"module {nn}: {'PASSED' if ok else 'NOT PASSED'}" + (f", hardware {'verified' if proven else 'NOT verified'}" if ready else "")); sys.exit(0 if ok else 1 if "failed" in states else 2)
