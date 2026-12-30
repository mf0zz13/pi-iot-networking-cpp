#!/usr/bin/env python3
"""Did the reader read the module? A trial of a reader (luna, haiku; not blind) counts only if the reader's session log shows every lesson, the
tutorial and the lab text, and the lab was handed in. Mike decided this on 30 December 2026.
  trial.py NN [luna|haiku]         the verdict on the last trial in the room, without a look at the quiz
  trial.py NN luna --session ID    look at an earlier session (the start of its id is enough). Its lab is gone if the room was filled again since

  counts      everything in read/ was shown to the reader to the end, and the lab was handed in
  void        the trial is over, and something of that is missing. The score doesn't matter, good or bad
  no verdict  the log is missing or cannot be read, there was no trial since the room was filled, or it was not finished
Exit code 0: counts. 1: void. 2: no verdict.

box.py grade asks this first and grades afterwards, so nobody knows the score when the verdict falls.

How it knows what was read: it looks for the lines of each file in what the tools answered, not at the commands. So it doesn't matter whether the
reader used read_file, cat or sed, and what a tool cut off is missing here just as it was missing for the reader. Hermes also masks text that
looks like a password. No reader can do anything about that, so a masked line counts as shown if the rest of it is there."""
import collections, datetime, json, re, sqlite3, sys, time
import evidence
from common import BOX, PROFILES, STUDENTS
COUNTS, VOID, NO_VERDICT = evidence.VERDICTS
QUIET = 30 * 60      # seconds. A session without an end that has been silent for longer than any command may take is dead, not running

class Unclear(Exception):
    """No verdict. state: unreadable, none (no trial since the room was filled), running, or broken off."""
    def __init__(self, why, state="unreadable"): super().__init__(why); self.state = state

def log(who): return PROFILES / f"course-{who}/state.db"
def when(stamp): return datetime.datetime.fromtimestamp(stamp).astimezone().isoformat(timespec="seconds")

def session(nn, who, wanted=None):
    """(id, start, is it the trial that the room holds now, what the tools answered in it) of the last session in the room since it was filled, or of the wanted one."""
    room, m = str(BOX / f"m{nn}" / who), evidence.manifest(nn)
    if not (m.get("rooms") or {}).get(who): raise Unclear(f"nobody knows what is in the room of {who}: run box.py pack")
    filled = datetime.datetime.fromisoformat(evidence.filled(m, who)).timestamp()
    try:
        db = sqlite3.connect(log(who).as_uri() + "?mode=ro", uri=True, timeout=30)
        try:
            found = db.execute("select id, parent_session_id, started_at, ended_at from sessions where cwd = ? order by started_at", (room,)).fetchall()
            now = [s for s in found if s[2] >= filled]; mine = [s for s in found if s[0].startswith(wanted)] if wanted else now[-1:]
            if wanted and len(mine) != 1: raise Unclear(f"{len(mine)} sessions in {room} start with {wanted}")
            if not mine: raise Unclear(f"no session of {who} since the room was filled ({when(filled)})", "none")
            name, parent, start, end = mine[0]; chain, older = [name], {s[0]: s[1] for s in found}
            while parent in older and parent not in chain: chain.append(parent); parent = older[parent]      # a long session can go on in a new one
            rows = [r for s in chain for r in db.execute("select tool_name, content, timestamp, tool_call_id from messages where session_id = ? and role = 'tool'", (s,))]
            calls = [c for s in chain for (t,) in db.execute("select tool_calls from messages where session_id = ? and tool_calls is not null", (s,)) for c in json.loads(t) or []]
        finally: db.close()
        answers = [(tool, reply(text)) for tool, text, *_ in rows]; asked = {c.get("id"): c.get("function") or {} for c in calls}
    except (sqlite3.Error, OSError, ValueError, TypeError) as e: raise Unclear(f"the session log {log(who)} cannot be read: {e}")
    if not any(tool == "kanban_complete" and isinstance(r, dict) and r.get("ok") is True for tool, r in answers):      # a provider's limit is not a reader who skipped something
        if end is None and time.time() - max([start, *(r[2] for r in rows)]) < QUIET: raise Unclear(f"{who} is still at work (session {name})", "running")
        raise Unclear(f"the session {name} of {who} ended before the card was finished: look at the card", "broken off")
    def path(call): a = reply(asked.get(call, {}).get("arguments")); return str(a.get("path") or "") if isinstance(a, dict) else ""
    said = [(path(row[3]) if tool == "read_file" else "", r.get("content") or r.get("output") or "" if isinstance(r, dict) else r) for row, (tool, r) in zip(rows, answers)]
    return name, start, bool(now) and now[-1][0] == name, [(p, t) for p, t in said if t and isinstance(t, str)]

def reply(text):
    """The answer of a tool. Hermes sometimes writes a note after the JSON, like [Tool loop warning: ...]: the note is left out, the answer stays."""
    try: return json.loads(text)
    except (ValueError, TypeError): pass
    try: r = json.JSONDecoder().raw_decode(text)[0]
    except (ValueError, TypeError): r = None
    return r if r and isinstance(r, dict) else text or ""      # a plain text can begin with a number or with {}

MASK = re.compile(r"((?<!\*)\*{3,4}(?!\*)|«redacted[^»]*»|\[REDACTED PRIVATE KEY\]|(?<=\S{6})\.\.\.(?=\S{4}))")      # what agent/redact.py of Hermes puts in place of a secret

def masked(line, answer):
    """Is this answer the line, with something hidden by Hermes? All that is still visible must stand in the line, in the same order, from its start to its end.
    «redacted» and abcdef...wxyz stand for one word (the second for a long one), *** also for several. So dots for words left out are not a mask."""
    first, *rest = MASK.split(answer); at = len(first)
    if not rest or not line.startswith(first): return False
    for k in range(0, len(rest), 2):
        mark, after = rest[k:k + 2]; last = k + 2 == len(rest); end = len(line) - len(after) if last else line.find(after, at + 1); hidden = line[at:end]
        if end <= at or last and not line.endswith(after): return False
        if mark[0] in ".«" and hidden != mark and (re.search(r"\s", hidden) or mark == "..." and len(hidden) < 8): return False
        at = end + len(after)
    return True

def shown(files, answers):
    """{file: numbers of its lines that stood in an answer}. answers: (path, text), the path only from read_file, which also names the number of every line.
    Elsewhere the text alone must tell. Many lines stand in several places, like a brace, so there a line counts only in a run: in the same order as in the
    file, with at least one line that stands nowhere else in read/, and two lines with text. So a list of headings is not a lesson that was read.
    A masked line can belong to such a run, but it is never the one line that proves it."""
    text = {name: [l.rstrip() for l in t.split("\n")] for name, t in files.items()}
    often = collections.Counter(l for lines in text.values() for l in lines if l); seen = {name: set() for name in files}
    for path, answer in answers:
        known = next((name for name in files if path == name or path.endswith("/" + name)), None)
        if known:
            for n, l in re.findall(r"^(\d+)\|(.*)$", answer, re.M):
                if 0 < int(n) <= len(text[known]) and (text[known][int(n) - 1] == l.rstrip() or masked(text[known][int(n) - 1], l.rstrip())): seen[known].add(int(n) - 1)
            continue
        for numbered in (False, True):      # read_file and cat -n put the line number in front
            place = collections.defaultdict(list)
            for j, l in enumerate(answer.split("\n")): place[(re.sub(r"^\s*\d+[|\t:]", "", l) if numbered else l).rstrip()].append(j)
            hiding = [(j, l) for l, js in place.items() if MASK.search(l) for j in js]
            for name, lines in text.items():
                shift = collections.defaultdict(list); guessed = set()
                for i, l in enumerate(lines):
                    for j in place.get(l, ()): shift[j - i].append(i)
                    for j, a in hiding:
                        if a != l and masked(l, a): shift[j - i].append(i); guessed.add((j - i, i))
                enough = min(2, sum(map(bool, lines)))
                for by, hits in shift.items():
                    run = []
                    for i in [*hits, None]:
                        if run and i != run[-1] + 1:
                            full = [k for k in run if lines[k]]
                            if len(full) >= enough and any(often[lines[k]] == 1 and (by, k) not in guessed for k in full): seen[name].update(run)
                            run = []
                        run.append(i)
    return seen

def gaps(lines, seen):
    """The lines with text that were not shown, as '3-17, 40'. Numbers from 1, as in an editor."""
    out = []; last = None
    for i, l in enumerate(lines):
        if not l.strip(): continue
        if i in seen: last = None
        elif last is None: out.append([i + 1, i + 1]); last = out[-1]
        else: last[1] = i + 1
    return ", ".join(str(a) if a == b else f"{a}-{b}" for a, b in out)

def judge(nn, who, wanted=None):
    """The verdict as it goes into the student's record. Says nothing about the quiz or the new task."""
    out = {"verdict": NO_VERDICT, "judged": evidence.now()}
    try:
        name, start, current, answers = session(nn, who, wanted); out.update(session=name, started=when(start), state="finished")
        room = BOX / f"m{nn}" / who; packed = {p: h for p, h in evidence.manifest(nn)["rooms"][who].items() if p.startswith("read/")}; here = evidence.tree(room)
        changed = [p for p in packed if here.get(p, "")[1:] != packed[p][1:]]
        if changed or not packed: raise Unclear(f"room {who}: {', '.join(changed[:4]) or 'read/'} is not what box.py put there")
        if not any(answers): raise Unclear(f"the session {name} holds no answer of any tool: has the format of the log changed?")
        files = {p: (room / p).read_text(encoding="utf-8") for p in packed}; seen = shown(files, answers)
        missing = {p: g for p, t in files.items() if (g := gaps(t.split("\n"), seen[p]))}
        code = {l.rstrip() for p in (room / "code").rglob("*") if p.is_file() and "code/" + str(p.relative_to(room / "code")) in evidence.manifest(nn)["rooms"][who] for l in p.read_text(errors="replace").split("\n")}
        opened = {p for p in missing if any(l.rstrip() not in code for i, l in enumerate(files[p].split("\n")) if i in seen[p])}      # a listing that the reader saw in the code folder is no opened lesson
        out["not_opened"] = [p for p in missing if p not in opened]; out["opened_in_part"] = {p: f"not shown: lines {g}" for p, g in missing.items() if p in opened}
        out["lab_handed_in"] = "lab" in evidence.handed_in(nn, who) if current else None
        if missing or out["lab_handed_in"] is False: out["verdict"] = VOID
        elif current: out["verdict"] = COUNTS
        else: out["why"] = "everything was read, but the room was filled again since, so nobody can see whether the lab was handed in"
    except Unclear as e: out.update(state=e.state, why=str(e))
    except (OSError, UnicodeDecodeError) as e: out.update(state="unreadable", why=f"the room of {who} cannot be read: {e}")
    return out

def in_words(t):
    parts = [f"not opened: {', '.join(t['not_opened'])}"] if t.get("not_opened") else []
    parts += [f"opened in part: {p} ({g})" for p, g in t.get("opened_in_part", {}).items()]
    if t.get("lab_handed_in") is False: parts.append("no lab handed in")
    return "; ".join([*parts, *([t["why"]] if t.get("why") else [])]) or "read everything, lab handed in"

if __name__ == "__main__":
    a = sys.argv[1:]; wanted = a.pop(a.index("--session") + 1) if "--session" in a[:-1] else None; a = [x for x in a if x != "--session"]
    if not 1 <= len(a) <= 2 or not re.fullmatch(r"\d\d", a[0]) or a[1:] and a[1] not in STUDENTS or wanted is not None and len(a) != 2: sys.exit(__doc__)
    found = {who: judge(a[0], who, wanted) for who in a[1:] or STUDENTS}
    if wanted: print("compared with the text that is in the room now")
    for who, t in found.items(): print(f"{a[0]} {who:6} {t['verdict']}: {in_words(t)}" + (f"  [{t['session'][:14]}, {t['started']}]" if t.get("session") else ""))
    verdicts = {t["verdict"] for t in found.values()}; sys.exit(2 if NO_VERDICT in verdicts else 1 if VOID in verdicts else 0)
