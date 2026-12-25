#!/usr/bin/env python3
"""Turn one module into a chain of cards on the 'course' board. Safe to run twice: existing cards are reused.
  pipeline.py start NN [--round 2] [--dry-run]   make the worktree and the cards (kind and focus come from BACKLOG.json)
  pipeline.py next [N]                           start the next N backlog items (default 1)
  pipeline.py part "Part 2"                      a continuity read across one part, after its modules are merged
  pipeline.py merge NN                           gate --ready, merge to main, push, rebuild the site
  pipeline.py status                             where every backlog item stands"""
import json, sys
from common import BENCH, BOX, EXAM, ROOT, WORK, load, module_dir, run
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

def status():
    data = cards(); data = data.get("tasks", data) if isinstance(data, dict) else data
    for item in BACKLOG:
        mine = [c for c in data if c.get("tenant") == f"m{item['module']}"]; g = load(MAIN / f"qa/gates/m{item['module']}.json") or {}
        if g.get("gate") == "ready" and g.get("passed"): state = "ready and merged"
        elif not mine: state = "not started"
        else: state = ", ".join(f"{c['title'].split(' ', 1)[1]}: {c['status']}" for c in mine if c["status"] not in ("done", "todo", "archived")) or "waiting"
        print(f"m{item['module']} {item['kind']:6} {state}")

def merge(nn):
    path = WORK / f"m{nn}"
    r = run([sys.executable, path / "hermes/scripts/gate.py", nn, "--ready"]); print(r.stdout)
    if r.returncode: sys.exit("not merged: the ready gate did not pass")
    if sh(["git", "-C", path, "status", "--porcelain"]): sh(["git", "-C", path, "add", "-A"]); sh(["git", "-C", path, "commit", "-m", f"Module {nn}: ready gate passed"])
    if sh(["git", "-C", MAIN, "status", "--porcelain"]): sys.exit(f"not merged: {MAIN} has uncommitted changes")
    sh(["git", "-C", MAIN, "pull", "--ff-only"]); sh(["git", "-C", MAIN, "merge", "--no-ff", "-m", f"Merge module {nn}", f"course/m{nn}"])
    r = run([MAIN / "code/check.sh", nn, "solution"])
    if r.returncode: sys.exit(f"merged locally but its lab fails on main; not pushed:\n{r.stdout[-1500:]}")
    sh(["git", "-C", MAIN, "push", "origin", "main"]); sh(["git", "-C", MAIN, "worktree", "remove", "--force", path])
    print(run([sys.executable, MAIN / "site/build.py"]).stdout, f"module {nn} merged and pushed")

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
    elif a[:1] == ["part"] and len(a) == 2: part(a[1])
    elif a[:1] == ["status"]: status()
    else: sys.exit(__doc__)
