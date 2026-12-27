#!/usr/bin/env python3
"""Turn one module into a chain of cards on the 'course' board. Safe to run twice: existing cards are reused.
  pipeline.py start NN [--round 2] [--dry-run]   make the worktree and the cards (kind and focus come from BACKLOG.json)
  pipeline.py next [N]                           start the next N backlog items (default 1)
  pipeline.py part "Part 2"                      a continuity read across one part, after its modules are merged
  pipeline.py preflight NN                       what would stop a release now? Changes nothing
  pipeline.py merge NN [--no-push]               preflight, gate --ready, test the merge, push it, then update main and the site.
                                                 Until the push has succeeded, main stays as it was. --no-push stops right before
                                                 it and prints the command that publishes: that is as far as a card in the background goes
  pipeline.py docs "MESSAGE" FILE…               commit and push STATUS.md or hermes/BACKLOG.json on main, by name
  pipeline.py status                             where every backlog item stands, and a warning for every open card that goes in circles
Checks that wait for the wired bench (qa/wired) don't stop a release. They keep "verified" out of the hardware block in STATUS.md, which
wired.py writes from the records. preflight, merge and docs make it again and refuse if the one in the commit differs."""
import collections, concurrent.futures, contextlib, json, os, pathlib, re, shutil, sys, tempfile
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
 ("visuals", "course-writer",  ["course-visuals"],              ("write",),        3, "tree"),
 ("exam",   "course-checker",  ["course-exam"],                 ("write", "visuals"), 2, "tree"),
 ("blind",  "course-luna",     ["course-blind"],                ("exam",),         1, "blind"),
 ("luna",   "course-luna",     ["course-student"],              ("exam",),         2, "luna"),
 ("haiku",  "course-haiku",    ["course-student"],              ("exam",),         2, "haiku"),
 ("review", "course-reviewer", ["course-review"],               ("blind", "luna", "haiku"), 3, "tree"),
 ("fix",    "course-writer",   ["course-fix", "course-verify"], ("review",),       3, "tree"),
 ("bench",  "course-checker",  ["course-bench"],                ("fix",),          3, "tree"),
 ("merge",  "course-lead",     ["course-merge"],                ("bench",),        1, "main"),
]
LEFT_OUT = {"finish": ("visuals",), "rebuild": (), "audit": ("write", "visuals")}      # which steps a kind of work in BACKLOG.json does without
TITLE = {"write": "write what is missing", "visuals": "draw and check the visuals", "exam": "set a hidden task and fill the student rooms", "blind": "quiz and task without the lessons", "luna": "take the module (Luna)",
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
    if key == "merge": note = "\nThis card runs in the background, and background work cannot push. Go as far as 'pipeline.py merge NN --no-push', then block the card with the command it prints. The lead publishes from the chat with Mike.".replace("NN", nn)
    if key in ("write", "visuals", "fix"): who = "\n".join(l for l in who.splitlines() if not l.startswith("Hidden task"))
    if key in ("blind", "luna", "haiku"): note = f"\nYour terminal opens somewhere else. Your very first command is: cd {path}\nUse full paths that start with {path}/ in the file tools."
    return f"Module {nn}, step '{key}'. Follow the skill attached to this card exactly; its last section says how to finish the card.\nWork folder: {path}{who}{note}"

def start(nn, round_="1", dry=False):
    item = next((i for i in BACKLOG if i["module"] == nn), None) or sys.exit(f"module {nn} is not in hermes/BACKLOG.json")
    if item["kind"] not in LEFT_OUT: sys.exit(f"module {nn}: '{item['kind']}' is no kind of work, only {', '.join(LEFT_OUT)}")
    slug = module_dir(nn).name; path = tree(nn, dry); ids = {}
    for key, profile, skills, after, hours, where in STAGES:
        if key in LEFT_OUT[item["kind"]]: continue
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

CIRCLES = (("changes_requested", "change requests: the next review approves the card or blocks it with both positions, it doesn't send it back again"),
           ("crashed", "crashes: read the log before it starts again"), ("rate_limited", "stops at a provider's limit: it waits, and so does everything after it"))
def circles(card):
    """What happened to this card twice or more. Counted over all its runs: the board's own counters start again after an unblock."""
    r = run(["hermes", "kanban", "--board", "course", "runs", card["id"], "--json"], timeout=120)
    try: n = collections.Counter(x["outcome"] for x in json.loads(r.stdout[r.stdout.index("["):]))
    except (ValueError, KeyError, TypeError): return [f"its runs cannot be read: {(r.stderr or r.stdout).strip()[-200:]}"]
    return [f"{n[outcome]} {what}" for outcome, what in CIRCLES if n[outcome] >= 2]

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
        print(f"m{nn} {item['kind']:7} {state}")
    started = [c for c in data if c["status"] not in ("done", "archived") and c.get("started_at")]     # every card, also those that belong to no module. Asking takes seconds per card
    with concurrent.futures.ThreadPoolExecutor(4) as pool:
        for c, found in zip(started, pool.map(circles, started)):
            for what in found: print(f"WARNING {c['id']} ({c['status']}, {c.get('assignee')}) \"{c['title']}\": {what}")

def git(*args, at=None): return run(["git", "-C", at or MAIN, *args])
def out(*args, at=None): return sh(["git", "-C", at or MAIN, *args])
def dirty(at, bad):
    """[(state, file)]. If git cannot say it, that is a blocker for the list bad: no answer looks just like a clean tree."""
    r = git("status", "--porcelain", "--untracked-files=all", at=at)
    if r.returncode: bad.append(f"git status failed in {at} ({r.returncode}), so nobody knows what is uncommitted there: {r.stderr.strip()[-300:]}")
    return [(l[:2], l[3:].strip('"')) for l in r.stdout.splitlines()]
def wrong_target(ask=git):
    """Where git would really fetch from and push to, after every setting that can redirect it. An answer counts only if git also says that it succeeded."""
    bad = []
    for what, args in (("fetches from", ["--all"]), ("pushes to", ["--push", "--all"])):
        r = ask("remote", "get-url", *args, "origin"); urls = r.stdout.splitlines()
        if r.returncode: bad.append(f"git remote get-url {' '.join(args)} origin failed ({r.returncode}), so nobody knows where origin {what}: {r.stderr.strip()[-300:]}")
        elif urls != [APPROVED]: bad.append(f"origin {what} {', '.join(urls) or 'nowhere'}; approved is only {APPROVED}")
    return bad

@contextlib.contextmanager
def server():
    """git for everything that goes over the network: ask("push", …). Anybody can change main's origin at any moment, also between a check and the push.
    So main's origin is only compared, never used. This is an empty repository of our own whose origin is APPROVED. It borrows main's commits, and of all
    settings it takes over only how to log in and how to use HTTP. Nobody else writes here, so what is checked here is what the push uses."""
    at = pathlib.Path(tempfile.mkdtemp(dir=TMP, prefix="send-")); env = {**os.environ, "GIT_CONFIG_GLOBAL": os.devnull, "GIT_CONFIG_NOSYSTEM": "1"}
    def ask(*args): return run(["git", "-C", at, *args], env=env)
    def need(r): return r.stdout if r.returncode == 0 else sys.exit(f"NOT PUBLISHED: git cannot prepare the way to {APPROVED}. Nothing was sent.\n{r.stderr.strip()[-500:]}")
    try:
        settings = need(git("config", "--list", "-z")).split("\0"); objects = need(git("rev-parse", "--path-format=absolute", "--git-path", "objects"))
        need(ask("init", "-q", "--bare", "--template=")); (at / "objects/info").mkdir(exist_ok=True); (at / "objects/info/alternates").write_text(objects)
        for key, given, value in (s.partition("\n") for s in settings):
            if key.startswith(("credential.", "http.")) or key == "core.askpass": need(ask("config", "--add", key, value if given else "true"))   # a name without a value means true
        need(ask("remote", "add", "origin", APPROVED)); bad = wrong_target(ask)
        if bad: stop("NOT PUBLISHED: something outside the repository redirects git. Nothing was sent:", bad)
        yield ask
    finally: shutil.rmtree(at, ignore_errors=True)

def remote_tip(ask):
    """The commit that is main on the server, or None if there is no clear answer."""
    r = ask("ls-remote", "origin", "refs/heads/main"); tips = [l.split("\t")[0] for l in r.stdout.splitlines() if l.endswith("\trefs/heads/main")]
    return tips[0] if r.returncode == 0 and len(tips) == 1 else None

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
        here = out("rev-parse", "main")
        with server() as ask: tip = remote_tip(ask)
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
    return bad + block_problems(path, rev)

def ask_wired(path, *args): return run([sys.executable, MAIN / "hermes/scripts/wired.py", *args], env={**os.environ, "COURSE_ROOT": str(path)})   # main's script: a branch does not bring its own
def claim_allowed(path, *nn): return ask_wired(path, "claim", *nn).returncode == 0
def block_problems(path, *rev):
    """Is the hardware block in STATUS.md what the records say? rev: as committed there; without it, as it is in the folder."""
    r = ask_wired(path, "block", "--check", *rev); return [] if r.returncode == 0 else [(r.stdout.strip() or f"the hardware block cannot be made: {r.stderr.strip()}")[-900:]]

def stop(title, bad): sys.exit(f"{title}\n" + "\n".join(f"  - {b}" for b in dict.fromkeys(bad)))
def fingerprint_of(f): return evidence.sha(f.read_bytes()) if f.exists() else None

def push(sha, old):
    """Push one commit as the new main, where old was, and ask the server whether it is there. Only that answer counts, not what git push says about itself.
    Returns "" if both say yes. If only the server says yes, the commit IS published, and this returns what git push complained about. Everything else exits."""
    bad = wrong_target()   # server() cannot be redirected, but if main's origin moved since the start, somebody is changing things: stop
    if bad: stop("NOT PUBLISHED: the push target changed during the release. Nothing was sent, and nothing was changed on the local main:", bad)
    with server() as ask: r = ask("push", "origin", f"{sha}:refs/heads/main"); tip = remote_tip(ask)
    said = f"git push ended with {r.returncode}"; rest = f"Nothing was changed on the local main.\n{r.stderr[-800:]}"
    if tip == sha:
        git("update-ref", "refs/remotes/origin/main", sha)   # a push from main itself would have noted this. Only a note: preflight asks the server
        return f"{said}, but the server confirms the commit.\n{r.stderr[-800:]}" if r.returncode else ""
    if r.returncode not in (0, 124) and tip == old: sys.exit(f"NOT PUBLISHED: {said}, and origin/main is still {old}. {rest}")
    sys.exit(f"NOT CONFIRMED: {said}; origin/main is {tip or 'unknown, the server gave no clear answer'}. The commit may have arrived or not. Don't try again before you know: does origin/main contain {sha}? {rest}")

def merge(nn, send=True):
    path = WORK / f"m{nn}"; branch = f"course/m{nn}"; record = f"qa/gates/m{nn}.json"; before = fingerprint_of(MAIN / BASELINE)
    bad = preflight(nn)
    if bad: stop(f"module {nn} cannot be released. Nothing was changed:", bad)
    tested = out("rev-parse", branch)
    r = run([sys.executable, MAIN / "hermes/scripts/gate.py", nn, "--ready"], env={**os.environ, "COURSE_ROOT": str(path)}, timeout=10000); print(r.stdout + r.stderr)   # main's gate: a branch does not bring its own
    if r.returncode: sys.exit("not merged: " + ("evidence is missing, out of date, malformed or without a verdict; nothing failed" if r.returncode == 2 else "the ready gate did not pass"))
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
    if not send: print(f"module {nn} is ready to publish, and NOT published: gate and merged version passed, nothing was sent, main was not changed.\nFrom the chat:  . {WORK}/settings.sh && cd {MAIN} && python3 hermes/scripts/pipeline.py merge {nn}"); return
    odd = push(sha, old)
    if odd: sys.exit(f"PUBLISHED, but the release is NOT finished: module {nn} is on origin/main as {sha}. Don't merge or push it again. Not done yet, in this order:\n"
                     f"  - git -C {MAIN} merge --ff-only {sha}\n  - python3 {MAIN}/site/build.py\n  - git -C {MAIN} worktree remove {path}\n{odd}")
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
    bad = main_blockers(changed=files) + block_problems(MAIN)
    if not [f for _, f in dirty(MAIN, bad) if f in files]: bad.append(f"no change in {', '.join(files)}")
    if bad: stop("nothing was changed:", bad)
    old = out("rev-parse", "main"); out("add", "--", *files); out("commit", "-m", message, "--", *files); sha = out("rev-parse", "main")
    try:
        bad = block_problems(MAIN, sha)                               # once more, on exactly what would go out
        if bad: stop("NOT PUBLISHED. Nothing was sent:", bad)
        odd = push(sha, old)
    except SystemExit: git("reset", "--soft", old); git("restore", "--staged", "--", *files); raise   # the text stays in the files, the commit goes
    if odd: sys.exit(f"PUBLISHED: {', '.join(files)} is on origin/main as {sha}, and the local main has the same commit. Nothing is left to do; don't send it again.\n{odd}")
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
    elif a[:1] == ["merge"] and len(a) == 2: merge(a[1], "--no-push" not in sys.argv)
    elif a[:1] == ["preflight"] and len(a) == 2:
        bad = preflight(a[1])
        if bad: stop(f"module {a[1]} cannot be released:", bad)
        print(f"module {a[1]}: nothing in the way before the ready gate")
    elif a[:1] == ["docs"] and len(a) >= 3: docs(a[1], a[2:])
    elif a[:1] == ["part"] and len(a) == 2: part(a[1])
    elif a[:1] == ["status"]: status()
    else: sys.exit(__doc__)
