#!/usr/bin/env python3
"""The gate: facts a script can check, so that no model has to be believed.
  gate.py NN            build gate: files, builds, tests, memory checkers, leftovers, secrets
  gate.py NN --ready    also: student results, findings, bench Pi. Needed before a merge.
Writes qa/gates/mNN.json, with the version it is about. Every check has a state:
  ok | failed | missing (no result) | stale (a result for another version) | malformed (a file of evidence that cannot be read, or a student's
  record that cannot be right: a wrong type, an impossible score, a result for something not handed in) | no verdict (a tool, a connection or a student's model stopped half-way, or a reader's trial is void
  because the module was not read, see trial.py: neither passed nor failed) | deferred (waits for the wired bench: not passed, but no reason to hold a release)
Exit code 0: software ready (ok and deferred only). 1: something failed. 2: nothing failed, but evidence is not there or cannot be used.
"hardware_verified" is a separate answer. It is true only if nothing is deferred either."""
import os, re, sys
import evidence, findings, visuals, wired
from common import ROOT, STUDENTS, TMP, load, module_dir, run, save
nn = sys.argv[1]; ready = "--ready" in sys.argv; checks = []
def check(name, ok, detail="", state=None):
    state = state or ("ok" if ok else "failed"); checks.append({"check": name, "ok": state == "ok", "state": state, "detail": "" if state == "ok" else str(detail)[-700:].encode(errors="replace").decode()})   # JSON can hold half a character, which no file can
def ran(name, r): state, why = evidence.outcome(r); check(name, state == "passed", why, None if state in ("passed", "failed") else state)
def listed(name, r, hits):
    """For checks that rest on a list from git. Without the list there is no answer, and an empty one would look clean."""
    if r.returncode: check(name, False, f"git failed ({r.returncode}): {r.stderr.strip()}", "no verdict")
    else: check(name, not hits, ", ".join(hits[:12]))
def git_status(): return run(["git", "-C", ROOT, "status", "--porcelain", "--untracked-files=all"])
def head(): return evidence.git("rev-parse", "HEAD").strip()
content = ROOT / f"content/m{nn}"; code = module_dir(nn); mygate = f"qa/gates/m{nn}.json"
(ROOT / mygate).unlink(missing_ok=True)   # a gate that breaks off must not leave the last answer behind
revision = head(); source = evidence.fingerprint(nn)   # revision: before the first check, so that a later commit cannot pass for the checked one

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
lost = evidence.unusable(f"qa/visuals/m{nn}.json"); seen = ("malformed", lost) if lost else visuals.state(nn)      # None: the module has no visuals
if seen: check("the visuals passed in a browser, as they are now", seen[0] == "ok", seen[1], seen[0])

if ready:
    dirty = lambda r: [l[3:] for l in r.stdout.splitlines() if l[3:] != mygate]; listed("everything is committed", r, dirty(r))
    used = [*(f"qa/students/m{nn}-{w}.json" for w in evidence.ROOMS), f"qa/findings/m{nn}.json", f"qa/bench/m{nn}.json", f"qa/bench/m{nn}-tests.json", f"qa/wired/m{nn}.json", f"qa/visuals/m{nn}.json"]
    broken = {f: why for f in used if (why := evidence.unusable(f))}; check("the evidence can be read", not broken, "; ".join(broken.values()), "malformed" if broken else None)
    def committed(f):
        """Compared as bytes: whether they are text at all is another question, answered above."""
        r = run(["git", "-C", ROOT, "show", f"{revision}:{f}"], text=False)
        try: return r.returncode == 0 and r.stdout == (ROOT / f).read_bytes()
        except OSError: return f in broken   # nobody can compare it, and the check above has stopped the release
    loose = [f for f in used if (ROOT / f).exists() and not committed(f)]; check("the evidence is in the commit", not loose, ", ".join(loose))   # git status is silent about ignored files
    s = {w: evidence.record(nn, w) for w in evidence.ROOMS}; other = {w: evidence.problem(nn, w, s[w]) for w in s}   # other: belongs to another student or version, to none, or cannot be read
    def result(w, field): return (other[w][0], None, other[w][1]) if other[w] else evidence.answer(s[w], field)
    def student(name, w, field, enough, detail):
        state, value, why = result(w, field)
        if state == "ok": check(name, enough(value), detail.format(value))   # only a usable value meets the threshold
        else: check(name, False, why, state)
    for w in STUDENTS:
        student(f"student {w}: lab passed", w, "lab_verified", lambda v: v, "see qa/students"); student(f"student {w}: quiz 10 of 12 or better", w, "quiz", lambda v: v >= 10, "scored {}")
    tries = {w: result(w, "transfer_passed") for w in STUDENTS}; solved = any(state == "ok" and value for state, value, _ in tries.values()); unsure = [state for state, *_ in tries.values() if state != "ok"]
    if solved or not unsure: check("a student passed the new task", solved, "neither did")   # one real success is enough
    else: check("a student passed the new task", False, "; ".join(f"{w}: {why or 'did not pass it'}" for w, (_, _, why) in tries.items()), "malformed" if "malformed" in unsure else unsure[0])
    student("blind quiz 6 of 12 or less", "blind", "quiz", lambda v: v <= 6, "scored {}")
    lost = broken.get(f"qa/findings/m{nn}.json"); bad, items = ([lost], []) if lost else findings.check(nn); state = "malformed" if lost else None; check("findings file is valid", not bad, "; ".join(bad), state)
    left = [f["id"] for f in items if f.get("status") != "closed" and f.get("severity") in ("blocker", "major")]; check("no open blocker or major finding", not bad and not left, lost or ", ".join(left), state)
    lost = wired.unusable(nn)
    if lost: check("bench and wired records", False, "; ".join(lost), "malformed")   # assess() needs all of them
    for name, state, detail in [] if lost else wired.assess(nn): check(name, state == "ok", detail, state)
    end = git_status(); listed("everything is still committed at the end", end, dirty(end))
check("nothing changed while the gate ran", (evidence.fingerprint(nn), head()) == (source, revision), f"started at {revision[:10]}, ended at {head()[:10]}: run it again")
states = {c["state"] for c in checks}; ok = states <= {"ok", "deferred"}; proven = ready and states == {"ok"}
save(ROOT / mygate, {"module": nn, "gate": "ready" if ready else "build", "passed": ok, "hardware_verified": proven, "revision": revision, "source": source, "when": evidence.now(), "machine": " ".join(os.uname()[i] for i in (0, 2, 4)), "checks": checks})
for c in checks: print({"ok": "ok  ", "deferred": "WAIT"}.get(c["state"], "FAIL"), c["check"], f"- {c['state']}: {c['detail'][:300]}".replace("\n", " ") if not c["ok"] else "")
print(f"module {nn}: {'PASSED' if ok else 'NOT PASSED'}" + (f", hardware {'verified' if proven else 'NOT verified'}" if ready else "")); sys.exit(0 if ok else 1 if "failed" in states else 2)
