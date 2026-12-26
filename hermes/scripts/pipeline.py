#!/usr/bin/env python3
"""Turn one module into a chain of cards on the 'course' board. Safe to run twice: existing cards are reused.
  pipeline.py start NN [--round 2] [--dry-run]   make the worktree and the cards (kind and focus come from BACKLOG.json)
  pipeline.py next [N]                           start the next N backlog items (default 1)
  pipeline.py part "Part 2"                      a continuity read across one part, after its modules are merged
  pipeline.py preflight NN                       what would stop a release now? Changes nothing
  pipeline.py merge NN                           preflight, gate --ready, test the merge, push it, then update main and the site.
                                                 Until the push has succeeded, main stays as it was
  pipeline.py docs "MESSAGE" FILE…               commit and push STATUS.md or hermes/BACKLOG.json on main, by name
  pipeline.py status                             where every backlog item stands
Checks that wait for the wired bench (qa/wired) don't stop a release. They stop every claim that the hardware was checked."""
import json, os, re, sys
import evidence, wired
from common import BENCH, BOX, EXAM, ROOT, TMP, WORK, load, module_dir, run
APPROVED = "https://github.com/mf0zz13/pi-iot-networking-cpp.git"   # the only place Mike allowed. Changing it is his decision
BASELINE = "qa/bench/baseline.json"                                 # evidence of the first run on the Pi: stays where it is, never part of a release
DOCS = ("STATUS.md", "hermes/BACKLOG.json")
MAIN = WORK.parent / "course" if not (ROOT / ".git").is_dir() else ROOT
BACKLOG = load(ROOT / "hermes/BACKLOG.json")["items"]
#  key      profile          skill(s)                         after              hours  where
STAGES = [
 ("write",  "course-writer",   ["course-write"],                (),                3, "tree"),
 ("exam",   "course-checker",  ["course-exam"],                 ("write",),        2, "tree"),
 ("blind",  "course-luna",     ["course-blind"],                ("exam",),         1, "blind"),
 ("luna",   "course-luna",     ["course-student"],              ("exam",),         2, "luna"),
 ("haiku",  "course-haiku",    ["course-student"],              ("exam",),         2, "haiku"),
 ("review", "course-reviewer", ["course-review"],               ("blind", "luna", "haiku"), 3, "tree"),
 ("fix",    "course-writer",   ["course-fix", "course-verify"], ("review",),       3, "tree"),
 ("bench",  "course-checker",  ["course-bench"],                ("fix",),          3, "tree"),
 ("merge",  "course-lead",     ["course-merge"],                ("bench",),        1, "main"),
]
TITLE = {"write": "write what is missing", "exam": "set a hidden task and fill the student rooms", "blind": "quiz and task without the lessons", "luna": "take the module (Luna)",
         "haiku": "take the module (Haiku)", "review": "review, change nothing", "fix": "fix the findings, then hand to the checker", "bench": "run it on the bench Pi", "merge": "gate, merge, publish"}

def sh(cmd, cwd=None):
    r = run(cmd, cwd=cwd)
    if r.returncode: sys.exit(f"failed: {' '.join(map(str, cmd))}\n{r.stdout}{r.stderr}")
    return r.stdout.strip()

def tree(nn, dry):
    path = WORK / f"m{nn}"; branch = f"course/m{nn}"
    if path.exists() or dry: return path
    known = run(["git", "-C", MAIN, "rev-parse", "--verify", "-q", branch]).returncode == 0
    sh(["git", "-C", MAIN, "worktree", "add", *([] if known else ["-b", branch]), path, *([branch] if known else ["main"])]); return path

def body(key, nn, item, path, slug):
    who = "" if key in ("blind", "luna", "haiku") else f"\nModule folder: content/m{nn}/ and code/{slug}/\nFocus for this round: {item['focus'] or 'nothing special; judge it as a whole'}\nHidden task folder: {EXAM}/m{nn} (never mention its content in the repository)\nBench Pi: ssh name '{BENCH}', only through hermes/scripts/bench.py" 
    note = "\nThis card has two roles. In the ready lane you are the writer: follow the skill course-fix. In the review lane you are the checker: follow the skill course-verify, not the general review skill." if key == "fix" else ""
    if key in ("write", "fix"): who = "\n".join(l for l in who.splitlines() if not l.startswith("Hidden task"))
    if key in ("blind", "luna", "haiku"): note = f"\nYour terminal opens somewhere else. Your very first command is: cd {path}\nUse full paths that start with {path}/ in the file tools."
    return f"Module {nn}, step '{key}'. Follow the skill attached to this card exactly; its last section says how to finish the card.\nWork folder: {path}{who}{note}"

def start(nn, round_="1", dry=False):
    item = next((i for i in BACKLOG if i["module"] == nn), None) or sys.exit(f"module {nn} is not in hermes/BACKLOG.json")
    slug = module_dir(nn).name; path = tree(nn, dry); ids = {}
    for key, profile, skills, after, hours, where in STAGES:
        if key == "write" and item["kind"] != "finish": continue
        ws = {"tree": path, "main": MAIN}.get(where) or BOX / f"m{nn}" / where
        if not dry: ws.mkdir(parents=True, exist_ok=True)
        if where in ("blind", "luna", "haiku") and not dry: ws.chmod(0o2770)
        cmd = ["hermes", "kanban", "--board", "course", "create", f"m{nn} {TITLE[key]}", "--body", body(key, nn, item, ws, slug), "--assignee", profile, "--workspace", f"dir:{ws}",
               "--idempotency-key", f"course-m{nn}-{key}-r{round_}", "--max-runtime", f"{hours}h", "--max-retries", "2", "--tenant", f"m{nn}", "--json"]
        for s in skills: cmd += ["--skill", s]
        for p in after:
            if p in ids: cmd += ["--parent", ids[p]]
        if dry: ids[key] = f"<{key}>"; print(f"{key:7} {profile:16} after {', '.join(p for p in after if p in ids) or '-':20} in {ws}"); continue
        out = sh(cmd); card = json.loads(out[out.index("{"):]); ids[key] = card.get("id") or card["task"]["id"]; print(f"{ids[key]}  {key:7} {profile}")

def cards():
    out = sh(["hermes", "kanban", "--board", "course", "list", "--json"]); return json.loads(out[min(i for i in (out.find("["), out.find("{")) if i >= 0):])

def stopped(card):
    """Why a card is not moving, from the board's last error. A provider that stops is not a module that fails."""
    e = str(card.get("last_failure_error") or "")
    if card["status"] in ("done", "archived", "running") or not e: return ""
    if re.search(r"content.?policy|safety|policy.?(blocked|denied)|guardrail|cyber|flagged", e, re.I): return " (FLAGGED by the provider: leave it for Mike. Don't repeat it, reword it or give it to another model)"
    if re.search(r"rate.?limit|usage.?limit|quota|overloaded|billing|server.?error|connection|\b(429|500|502|503|529)\b", e, re.I): return " (interrupted by the provider, no verdict: the board tries again)"
    return f" (failed: {e[:80]})"

def status():
    data = cards(); data = data.get("tasks", data) if isinstance(data, dict) else data
    for item in BACKLOG:
        nn = item["module"]; mine = [c for c in data if c.get("tenant") == f"m{nn}"]; g = load(MAIN / f"qa/gates/m{nn}.json") or {}
        if g.get("gate") == "ready" and g.get("passed"):
            source = evidence.fingerprint(nn, root=MAIN); same = g.get("source") == source; n = wired.tally((load(MAIN / f"qa/wired/m{nn}.json") or {}).get("checks", []), source)
            state = "software ready and merged" if same else "merged, but changed since its gate: gate it again"
            if same and g.get("hardware_verified") and claim_allowed(MAIN, nn): state += ", hardware verified"     # the gate's answer is old: the records are asked again
            else: state += ", hardware NOT verified (" + (", ".join(f"{n[k]} {word}" for k, word in (("failed", "FAILED"), ("again", "to check again"), ("waiting", "not checked yet")) if n[k]) or f"see wired.py claim {nn}") + ")"
        elif not mine: state = "not started"
        else: state = ", ".join(f"{c['title'].split(' ', 1)[1]}: {c['status']}{stopped(c)}" for c in mine if c["status"] not in ("done", "todo", "archived")) or "waiting"
        print(f"m{nn} {item['kind']:6} {state}")

def git(*args, at=None): return run(["git", "-C", at or MAIN, *args])
def out(*args, at=None): return sh(["git", "-C", at or MAIN, *args])
def dirty(at, bad):
    """[(state, file)]. If git cannot say it, that is a blocker for the list bad: no answer looks just like a clean tree."""
    r = git("status", "--porcelain", "--untracked-files=all", at=at)
    if r.returncode: bad.append(f"git status failed in {at} ({r.returncode}), so nobody knows what is uncommitted there: {r.stderr.strip()[-300:]}")
    return [(l[:2], l[3:].strip('"')) for l in r.stdout.splitlines()]
def remote_tip():
    r = git("ls-remote", "origin", "refs/heads/main"); return r.stdout.split()[0] if r.returncode == 0 and r.stdout else None

def wrong_target():
    """Where git would really fetch from and push to, after every setting that can redirect it."""
    bad = []
    for what, args in (("fetches from", ["--all"]), ("pushes to", ["--push", "--all"])):
        urls = git("remote", "get-url", *args, "origin").stdout.split()
        if urls != [APPROVED]: bad.append(f"origin {what} {', '.join(urls) or 'nowhere'}; approved is only {APPROVED}")
    return bad

def main_blockers(changed=()):
    """What is wrong with main or with the place we push to. changed: files that may differ because we are about to commit them."""
    bad = wrong_target()
    if git("symbolic-ref", "--short", "-q", "HEAD").stdout.strip() != "main": bad.append(f"{MAIN} is not on the branch main")
    for f in ("MERGE_HEAD", "CHERRY_PICK_HEAD", "REVERT_HEAD", "rebase-merge", "rebase-apply"):
        if (MAIN / git("rev-parse", "--git-path", f).stdout.strip()).exists(): bad.append(f"an unfinished git operation in {MAIN}: {f}")
    for state, f in dirty(MAIN, bad):
        if f == BASELINE and state[0] in " ?" and "D" not in state: continue      # evidence that lies there on purpose
        if f not in changed: bad.append(f"{MAIN} has an uncommitted change: {state} {f}")
    if not bad:                                                       # ask the server only if it is the right one
        tip = remote_tip(); here = out("rev-parse", "main")
        if tip is None: bad.append("origin does not answer")
        elif tip != here: bad.append(f"main is {here[:10]}, origin/main is {tip[:10]}: bring them together first (git pull --ff-only), then gate again")
    return bad

def preflight(nn, rev=None):
    """Everything that would stop a release, found without changing anything. An empty list means go. rev: the commit to release, if it is already fixed."""
    path = WORK / f"m{nn}"; branch = f"course/m{nn}"; bad = main_blockers(); rev = rev or branch
    if not path.is_dir(): return [*bad, f"no worktree {path}"]
    if git("symbolic-ref", "--short", "-q", "HEAD", at=path).stdout.strip() != branch: bad.append(f"{path} is not on the branch {branch}")
    bad += [f"{path} has an uncommitted change: {s} {f}" for s, f in dirty(path, bad) if f != f"qa/gates/m{nn}.json"]
    if git("merge-base", "--is-ancestor", "main", rev).returncode: bad.append(f"{branch} does not contain the current main, so its results are for a different whole: merge main into it, then test and gate again")
    elif BASELINE in out("diff", "--name-only", "main", rev).splitlines(): bad.append(f"{branch} changes {BASELINE}, which is not part of a release")
    return bad + [f"claims that the hardware was checked, but it was not: {c}" for c in wired.claims(path) if not claim_allowed(path)]

def claim_allowed(path, *nn): return run([sys.executable, MAIN / "hermes/scripts/wired.py", "claim", *nn], env={**os.environ, "COURSE_ROOT": str(path)}).returncode == 0

def stop(title, bad): sys.exit(f"{title}\n" + "\n".join(f"  - {b}" for b in dict.fromkeys(bad)))
def fingerprint_of(f): return evidence.sha(f.read_bytes()) if f.exists() else None

def push(sha):
    """Push one commit as the new main and ask the server whether it is there. Only that answer counts.
    The target was checked at the start, but tests ran since then. What remains is the moment between this look and git's own."""
    bad = wrong_target()
    if bad: stop("NOT PUBLISHED: the push target changed during the release. Nothing was sent, and nothing was changed on the local main:", bad)
    r = git("push", "origin", f"{sha}:refs/heads/main"); tip = remote_tip()
    if r.returncode == 0 and tip == sha: return
    there = "origin/main has it all the same: look before you do anything else" if tip == sha else f"origin/main is {tip or 'unknown'}"
    sys.exit(f"{'NOT PUBLISHED' if r.returncode else 'NOT CONFIRMED'}: git push ended with {r.returncode}; {there}. Nothing was changed on the local main.\n{r.stderr[-800:]}")

def merge(nn):
    path = WORK / f"m{nn}"; branch = f"course/m{nn}"; record = f"qa/gates/m{nn}.json"; before = fingerprint_of(MAIN / BASELINE)
    bad = preflight(nn)
    if bad: stop(f"module {nn} cannot be released. Nothing was changed:", bad)
    tested = out("rev-parse", branch)
    r = run([sys.executable, MAIN / "hermes/scripts/gate.py", nn, "--ready"], env={**os.environ, "COURSE_ROOT": str(path)}, timeout=10000); print(r.stdout + r.stderr)   # main's gate: a branch does not bring its own
    if r.returncode: sys.exit("not merged: " + ("evidence is missing, out of date or without a verdict; nothing failed" if r.returncode == 2 else "the ready gate did not pass"))
    g = load(path / record)
    out("add", "--", record, at=path); out("commit", "-m", f"Module {nn}: ready gate passed", "--", record, at=path)
    # The gate takes minutes, and somebody may have worked meanwhile. So the release is one fixed commit from here on: the checked one plus the gate's record, nothing else
    old = out("rev-parse", "main"); tip = out("rev-parse", branch); bad = preflight(nn, tip)
    def moved(): return [f"{branch} got new commits during the release: gate it again"] if out("rev-parse", branch) != tip else []
    if g["revision"] != tested or out("rev-parse", f"{tip}^@") != tested or out("diff", "--name-only", tested, tip) != record or json.loads(out("show", f"{tip}:{record}")) != g: bad.append(f"{branch} is not the version that the gate checked ({g['revision'][:10]}) plus its record")
    if g["source"] != evidence.fingerprint(nn, rev=tip, root=path): bad.append(f"the lessons or the code in {branch} are not the ones that the gate checked")
    bad += moved()
    if bad: stop(f"module {nn} cannot be released. main was not changed:", bad)
    waits = [c for c in g["checks"] if c["state"] == "deferred"]; note = "".join(f"\n\nNot checked on hardware: {c['check']}: {c['detail']}" for c in waits)
    sha = out("commit-tree", f"{tip}^{{tree}}", "-p", old, "-p", tip, "-m", f"Merge module {nn}{note}")   # main contains nothing that the branch lacks, so the branch's files are the merge
    trial = TMP / f"release-m{nn}-{sha[:10]}"; out("worktree", "add", "--detach", trial, sha)
    try:
        for what, cmd in (("its lab", [trial / "code/check.sh", nn, "solution"]), ("the website", [sys.executable, trial / "site/build.py"])):
            r = run(cmd, env={**os.environ, "BUILD_ROOT": str(TMP / f"build-{trial.name}")})
            if r.returncode: sys.exit(f"NOT PUBLISHED: {what} fails in the merged version. main was not changed.\n{(r.stdout + r.stderr)[-1500:]}")
    finally: git("worktree", "remove", "--force", trial); run(["rm", "-rf", TMP / f"build-{trial.name}"])
    bad = moved()
    if bad: stop("NOT PUBLISHED. main was not changed:", bad)
    push(sha)
    after = []
    def then(what, r):
        if r.returncode: after.append(f"{what} failed: {(r.stderr or r.stdout).strip()[-300:]}")
    then("updating the local main", git("merge", "--ff-only", sha))
    if not after: then("rebuilding the website", run([sys.executable, MAIN / "site/build.py"])); then(f"removing the worktree {path}", git("worktree", "remove", path))
    if fingerprint_of(MAIN / BASELINE) != before: after.append(f"{BASELINE} changed during the release")
    if after: stop(f"module {nn} is on origin/main as {sha[:10]}, but the release is NOT finished:", after)
    print(f"module {nn} merged and pushed: {sha[:10]}. " + (f"Hardware NOT verified: {'; '.join(c['detail'] for c in waits)}" if waits else "Hardware verified"))

def docs(message, files):
    wrong = [f for f in files if f not in DOCS]
    if wrong or not files: sys.exit(f"only {', '.join(DOCS)} can go to main this way")
    bad = main_blockers(changed=files); bad += [f"claims that the hardware was checked, but it was not: {c}" for c in wired.claims(MAIN) if not claim_allowed(MAIN)]
    if not [f for _, f in dirty(MAIN, bad) if f in files]: bad.append(f"no change in {', '.join(files)}")
    if bad: stop("nothing was changed:", bad)
    old = out("rev-parse", "main"); out("add", "--", *files); out("commit", "-m", message, "--", *files); sha = out("rev-parse", "main")
    try: push(sha)
    except SystemExit: git("reset", "--soft", old); git("restore", "--staged", "--", *files); raise   # the text stays in the files, the commit goes
    print(f"pushed {', '.join(files)}: {sha[:10]}")

def part(name):
    mods = [m["number"] for d in sorted((ROOT / "content").glob("m*")) if (m := load(d / "meta.json")) and m["part"].startswith(name)]
    if not mods: sys.exit(f"no part starts with '{name}'")
    print(sh(["hermes", "kanban", "--board", "course", "create", f"continuity: {name}", "--assignee", "course-reviewer", "--workspace", f"dir:{MAIN}", "--skill", "course-continuity", "--max-runtime", "3h",
              "--idempotency-key", f"course-part-{name}", "--body", f"Read modules {', '.join(mods)} in order, as one book. Follow the skill course-continuity.", "--json"])[:200])

if __name__ == "__main__":
    a = [x for x in sys.argv[1:] if not x.startswith("--")]; dry = "--dry-run" in sys.argv; rnd = sys.argv[sys.argv.index("--round") + 1] if "--round" in sys.argv else "1"
    if a[:1] == ["start"] and len(a) >= 2: start(a[1], rnd, dry)
    elif a[:1] == ["next"]:
        data = cards(); data = data.get("tasks", data) if isinstance(data, dict) else data; used = {c.get("tenant") for c in data}
        for i in [i for i in BACKLOG if f"m{i['module']}" not in used][: int(a[1]) if len(a) > 1 else 1]: print(f"module {i['module']}"); start(i["module"])
    elif a[:1] == ["merge"] and len(a) == 2: merge(a[1])
    elif a[:1] == ["preflight"] and len(a) == 2:
        bad = preflight(a[1])
        if bad: stop(f"module {a[1]} cannot be released:", bad)
        print(f"module {a[1]}: nothing in the way before the ready gate")
    elif a[:1] == ["docs"] and len(a) >= 3: docs(a[1], a[2:])
    elif a[:1] == ["part"] and len(a) == 2: part(a[1])
    elif a[:1] == ["status"]: status()
    else: sys.exit(__doc__)
