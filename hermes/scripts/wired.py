#!/usr/bin/env python3
"""The register of checks that only the wired bench can make: qa/wired/mNN.json. A check waits here until somebody has done it; it never counts as passed.
  wired.py scan NN [--write]         every place in the lessons that promises something about the real Pi; --write enters the new ones
  wired.py add NN "WHAT" NEEDS…      a check the text does not mention           NEEDS: leds, sensor, hands (press, pull, power off, look)
  wired.py sort NN ID NEEDS…         say what an entry needs. Until then it counts as needing everything
  wired.py result NN ID passed|failed --by WHO --evidence "…"     after it was done on the wired bench
  wired.py withdraw NN ID --by WHO --evidence "why"               only when the text no longer promises it
  wired.py report NN --by WHO [--resolved "…"] [--waive "Mike's words"]      write the bench verdict qa/bench/mNN.json from the records
  wired.py list [NN]                 what the final wired review still has to do
  wired.py claim [NN]                may we say "verified on hardware"? Exit code 0 only if every check was made and passed
What is wired stands in $COURSE_WORK/bench.json; Mike decides that. An entry may wait only while something it needs is not wired there.
A pass counts for the module as it was, and for what the entry asked at that time. If either changes, the check is open again.
A failed check is a failure, wired or not: it leaves the register only by passing."""
import argparse, collections, json, re, sys
import evidence
from common import ROOT, WORK, load, module_dir, save
NEEDS = ("leds", "sensor", "hands"); STATUS = ("waiting", "passed", "failed", "withdrawn")
SIGNED = "bench verdict by a checker"; RUNS = ("plain", "memory checkers")   # what bench.py test has to leave behind
VERDICT = {"failed": "failed", "waiting": "wired checks deferred", "passed": "passed"}
def file(nn): return ROOT / f"qa/wired/m{nn}.json"
def items(nn): return (load(file(nn)) or {}).get("checks", [])
def modules(): return [p.name[1:3] for p in sorted((ROOT / "code").glob("m[0-9][0-9]-*"))]
def outsider(who): return who and who.strip() not in ("", "course-writer")   # the author does not sign off the author's work

def places(nn):
    """{place: text} for every promise about the real Pi. A place is file › heading › running number under that heading."""
    found = {}
    for f in sorted((ROOT / f"content/m{nn}").glob("*.md")):
        heading, fenced, count = "start", False, {}
        for line in f.read_text().splitlines():
            if line.startswith("```"): fenced = not fenced
            if fenced: continue
            title = re.match(r"#+ (.+)", line)
            if title: heading = title[1].strip()
            if re.search(r"Expected on the Pi|\*\*On the bench:" if not title else r"\bOn the bench\b", line):
                count[heading] = count.get(heading, 0) + 1; found[f"{f.name} › {heading} › {count[heading]}"] = line.strip()[:240]
    return found

def wiring():
    """{need: is it wired?} or None if nobody has said so."""
    b = load(WORK / "bench.json")
    if not b or "leds_wired" not in b or "sensor_wired" not in b: return None
    return {"leds": bool(b["leds_wired"]), "sensor": bool(b["sensor_wired"]), "hands": bool(b["leds_wired"] and b["sensor_wired"])}

def lacking(item, have): return [n for n in (item.get("needs") or NEEDS) if not have[n]]

def asked(item): return evidence.digest([json.dumps([item.get("id"), item.get("place"), item.get("what"), sorted(item.get("needs") or NEEDS)], ensure_ascii=False)])
def standing(item, source):
    """waiting, failed, withdrawn, passed; or 'again' for a pass that was for another version or another question."""
    return "again" if item.get("status") == "passed" and (item.get("source"), item.get("asked")) != (source, asked(item)) else item.get("status")
def undone(items_, source): return [i for i in items_ if standing(i, source) in ("waiting", "again")]
def tally(items_, source): return collections.Counter(standing(i, source) for i in items_)

def invalid(nn):
    """Problems with the register itself. Also reads its history: an entry cannot vanish, and a failure cannot turn into missing wiring."""
    bad, seen, mine, here = [], {}, items(nn), places(nn)
    for i in mine:
        name = i.get("id", "entry without id")
        if name in seen: bad.append(f"{name}: used twice")
        seen[name] = i
        if i.get("status") not in STATUS: bad.append(f"{name}: status must be one of {STATUS}")
        if not i.get("what"): bad.append(f"{name}: 'what' is empty")
        if set(i.get("needs", [])) - set(NEEDS): bad.append(f"{name}: needs must be from {NEEDS}")
        if i.get("status") in ("passed", "failed", "withdrawn") and not (str(i.get("evidence", "")).strip() and outsider(i.get("by"))): bad.append(f"{name}: '{i['status']}' needs evidence, and somebody other than the writer")
        if i.get("status") in ("passed", "failed") and not i.get("source"): bad.append(f"{name}: does not say which version was checked")
        if i.get("status") == "withdrawn" and i.get("place") in here: bad.append(f"{name}: withdrawn, but the text still promises it")
    rel = f"qa/wired/m{nn}.json"
    for rev in evidence.git("log", "--format=%H", "HEAD", "--", rel).split():
        if not evidence.git("ls-tree", rev, "--", rel).strip(): continue   # deleted in this commit
        try: before = json.loads(evidence.git("show", f"{rev}:{rel}", errors="replace")).get("checks", [])   # a damaged letter in an old version hides no entry
        except (ValueError, AttributeError): bad.append(f"{rel} cannot be read in {rev[:8]}, so a failure may be lost there. Only a branch without that version can go out"); continue
        for old in before:
            now = seen.get(old.get("id"))
            if now is None: bad.append(f"{old.get('id')}: was in the register in {rev[:8]} and is gone")
            elif old.get("status") == "failed" and now.get("status") == "waiting": bad.append(f"{old['id']}: failed in {rev[:8]}; a failure is not missing wiring")
            elif old.get("status") == "failed" and now.get("status") == "withdrawn" and now.get("by") != "Mike": bad.append(f"{old['id']}: failed in {rev[:8]}; only Mike can withdraw it")
    return list(dict.fromkeys(bad))

def assess(nn, report=None):
    """[(check, state, detail)]. States: ok, failed, missing, stale, no verdict, deferred. Only 'deferred' lets a routine release through, and it is not 'ok'."""
    out, mine, have, source = [], items(nn), wiring(), evidence.fingerprint(nn)
    if report is None: report = load(ROOT / f"qa/bench/m{nn}.json") or {}
    add = lambda name, state, detail="": out.append((name, state, detail))
    waiver = report.get("verdict") == "waived by Mike"; signed = report.get("by") == "Mike" and str(report.get("waiver", "")).strip()   # anybody can type the words into the file by mistake
    waived = waiver and signed and report.get("source") == source
    # 1. the ordinary tests with pretend hardware: they need the Pi, not the breadboard
    t = load(ROOT / f"qa/bench/m{nn}-tests.json") or {}; name = "ordinary tests passed on the bench Pi"; runs = t.get("runs") or {}; absent = [k for k in RUNS if k not in runs]
    failed = [k for k, r in runs.items() if r.get("state") == "failed"]; excused = lambda k, r: k == "memory checkers" and r.get("state") == "no verdict" and r.get("tool_missing") is True   # the tool cannot start on that Pi, and the run says so
    if failed: add(name, "failed" if t.get("code") == evidence.fingerprint(nn, "code") else "stale", f"{', '.join(failed)}: failed at {t.get('revision', '?')[:10]}; run bench.py test {nn} on the corrected code")
    elif waived: add(name, "deferred", "waived by Mike: " + report["waiver"])
    elif absent: add(name, "missing", f"no result for: {', '.join(absent)}. Run bench.py test {nn}; it needs no wiring")
    elif t.get("code") != evidence.fingerprint(nn, "code"): add(name, "stale", f"ran {t.get('revision', '?')[:10]}; the code has changed since: run bench.py test {nn} again")
    elif "Raspberry Pi 4" not in t.get("board", ""): add(name, "no verdict", f"ran on '{t.get('board', '?')}', not on a Raspberry Pi 4")
    elif open_runs := [k for k, r in runs.items() if r.get("state") != "passed" and not excused(k, r)]: add(name, "no verdict", f"{', '.join(open_runs)}: did not finish: run it again")
    else: add(name, "ok")
    # 2. the register
    bad = invalid(nn); known = {i.get("place") for i in mine}; new = [p for p in places(nn) if p not in known]
    add("register of wired checks is valid", "failed" if bad else "ok", "; ".join(bad))
    add("every promise about the real Pi is in the register", "missing" if new else "ok", f"{len(new)} not entered (wired.py scan {nn} --write): " + "; ".join(new[:4]) if new else "")
    broken = [i["id"] for i in mine if i.get("status") == "failed"]
    if report.get("verdict") == "failed" and not broken: broken = [f"qa/bench/m{nn}.json says failed"]
    add("no known failure on the hardware", "failed" if broken else "ok", ", ".join(broken))
    open_ = undone(mine, source)
    if not open_: add("wired checks done", "ok")
    elif waived: add("wired checks done", "deferred", "waived by Mike: " + report["waiver"])
    elif have is None: add("wired checks done", "missing", f"{WORK}/bench.json does not say what is wired")
    else:
        due = [i["id"] for i in open_ if not lacking(i, have)]
        add("wired checks done", "missing" if due else "deferred", f"the bench is wired for {', '.join(due)}: do them now" if due else f"{len(open_)} wait for the wired bench: " + ", ".join(i["id"] for i in open_))
    # 3. the checker's verdict has to say the same as the records
    name = SIGNED; want = verdict(out)
    if not report: add(name, "missing", f"no qa/bench/m{nn}.json: wired.py report {nn} --by course-checker")
    elif report.get("verdict") == "failed": add(name, "failed", "the verdict is 'failed'")
    elif waiver and not signed: add(name, "failed", f"a waiver needs Mike's signature and his words; this one is signed by {report.get('by')}")
    elif report.get("source") != source: add(name, "stale", "the module changed after the verdict")
    elif not outsider(report.get("by")): add(name, "failed", "signed by the writer or by nobody")
    elif want == "incomplete": add(name, "stale", "the records behind it are missing or out of date, see above")
    elif not waived and report.get("verdict") != want and not (want == "passed" and report.get("verdict") == "passed with notes"): add(name, "failed", f"says '{report.get('verdict')}', the records say '{want}'")
    else: add(name, "ok")
    return out

def verdict(checks):
    states = {s for _, s, _ in checks}
    if "failed" in states: return "failed"
    if states - {"ok", "deferred"}: return "incomplete"
    return VERDICT["waiting"] if "deferred" in states else "passed"

def unusable(nn): return [why for f in (f"qa/bench/m{nn}.json", f"qa/bench/m{nn}-tests.json", f"qa/wired/m{nn}.json") if (why := evidence.unusable(f))]
def unproven(nn): return unusable(nn) or [f"{c}: {d or s}" for c, s, d in assess(nn) if s != "ok"]

KIND = r"(?:hardware|wired|wiring|breadboard|bench|physical)"
CLAIM = re.compile(r"\b(?:hardware[- ]verified|(?:verified|proven|confirmed) on (?:the )?(?:real )?(?:hardware|breadboard|bench)|every (?:module|lab) (?:was|has been) (?:run|tested|checked) on (?:the|a) real"
    rf"|{KIND}[- ](?:checks?|tests?|testing|review|verification)[\s:,]+(?:(?:is|are|was|were|has|have|been|now|all|successfully)\s+)*(?:pass(?:ed|es)?|succeeded|done|complete[d]?|successful)"
    rf"|(?:all|every|each)\s+(?:(?:of|the|our|its)\s+)*(?:checks?|tests?)\s+on\s+the\s+(?:real\s+)?(?:hardware|breadboard|wired bench)\s+(?:(?:is|are|was|were|has|have|been|now)\s+)*(?:pass(?:ed|es)?|succeeded|done|complete[d]?|successful))\b", re.I)
# The same in ordinary sentences: "we tested every lab on the wired bench", "on the breadboard, all labs passed", "we completed all wired checks".
# "On the bench Pi" is no claim: the ordinary tests run there, without wires
S = r"[\s*_`'\"-]+"; GAP = rf"(?:,?{S}(?!(?:not|never|no|none|nothing|without|except|until|before|cannot|waits?|waiting|needs?|remains?|depends?)\b)[^\W_]+)"
PLACE = rf"(?:on|with|using){S}(?:(?:the|a|an|our|your|this|its){S})?(?:wired{S}(?:hardware|breadboard|bench|board|circuit|setup|(?:Raspberry{S})?Pi)|(?:(?:real|actual|physical){S})?(?:hardware|breadboard|circuit|bench(?!{S}Pi\b)))\b(?!{S}(?:simulated|missing|switched))"
DONE = rf"(?:(?:re)?(?:tested|checked)|verified|validated|confirmed|proven|proved|tried|demonstrated|completed|ran|(?:has|have|been|was|were){S}run|passed|passes|pass|worked|works|succeeded)"
ALL = rf"(?:(?:(?:all|every|each|the|our|its|their|of|these|remaining|outstanding|required|planned|final){S})+(?:\d+{S})?)?"
SAID = re.compile(rf"\b(?:{DONE}{GAP}{{0,9}}?{S}{PLACE}|{PLACE}{GAP}{{0,9}}?,?{S}{DONE}\b|(?:passed|completed|finished|did|done|made|ran|performed){S}{ALL}(?:hardware|wired|wiring|breadboard|physical){S}(?:checks?|tests?|testing|review|verification)\b|(?:hardware|breadboard)-(?:tested|checked|proven)\b)", re.I)
AHEAD = re.compile(rf"\b(?:(?:will|must|should|shall|can|could|may|might|would|to|only)(?:{S}(?:only|still|now|later|first|then|also))*(?:{S}(?:be|get))?|(?:once|if|unless|whether)(?:{S}\w+){{0,6}})[\s*_`'\"-]*$", re.I)   # a plan or a condition
DENIAL = re.compile(r"\b(?:not(?!\W+only\b)|never|nothing|no|none|nobody|neither|cannot|without|\w+n['’]t|until|before)\b(?:[\s*_`'\"-]+\w+){0,6}[\s*_`'\"-]*$", re.I)   # in the same clause: "nothing is left: all hardware checks passed" is no denial
PARTLY = re.compile(r"\b(\d+) of (?:the )?(\d+)\s*$")                 # "3 of 12 hardware checks passed" is honest, "12 of 12" is the claim
# What a reader doesn't see: *, _ and ` around words. A * between spaces is a bullet, and the _ in snake_case is a letter
EMPHASIS = re.compile(r"(?<!\s)\*+|\*+(?!\s)|`+|(?<![^\W_])_+|_+(?![^\W_])")
TAG = re.compile(r"</?(?:b|strong|i|em|u|mark|code|span|a)\b[^<>]*>", re.I); LINK = re.compile(r"!?\[([^\[\]]*)\](?:\([^()]*\)|\[[^\[\]]*\])")   # the same in HTML, and links
# Where one statement ends and the next begins. Two newlines: another paragraph, heading, item or quote. \v: still the same block, but a new line or clause for the reader.
# A denial, a plan or a count speaks only for its own statement: "3 of 12" in the quiz result says nothing about the hardware
BREAK = re.compile(r"<br\s*/?>", re.I); BLOCK = re.compile(r"(?:[-+*]|\d{1,9}[.)])(?:\s|$)|#{1,6}(?:\s|$)"); RULE = re.compile(r"[-=*_\s]+"); FENCE = re.compile(r"```[^`]*$|~~~")
NEW = re.compile(r"[\W_]*(?:\d+ of (?:the )?\d+\b|(?!(?:Mike|Raspberry|Pi|LEDs?|Linux|GPIO|I2C|TMP102|MQTT|TLS|SSH|TCP|UDP|GitHub)\b)[A-Z])")   # a capital at the start of a line starts a sentence, unless the word always has one
ONGOING = re.compile(r"(?:,|\b(?:until|before|once|if|unless|whether|when|after|and|or|but|that|the|an?|of|on|with|for|to|by|in))$", re.I)      # or the line before cannot end there: "until", "and"
CLAUSE = re.compile(rf"((?:\b(?:and|but)|,(?=[^,.;:!?\v\n]*(?:[.;:!?\v\n]|$)))(?=\s(?:we\b|(?:all|every|each)\b(?!{S}{DONE})))|(?<=[\w'\"]) --?(?=\s(?:(?!\s--?\s)[^.;:!?\v\n])*(?:[.;:!?\v\n]|$)))\s", re.I)   # two commas or two dashes hold an aside
OPEN = re.compile(r"(?:\b(?:until|before|once|if|unless|whether|when|after|will|must|should|shall|can|could|may|might|would)\b|(?<=[\w'\"]) --?\s)[^.;:!?\v\n]*$", re.I)   # "until the LEDs are wired and all checks are done": one condition for both
EDGE = re.compile(r"\v|\n\n")
def blocks(text):
    """The text with its line breaks as Markdown shows them: a soft wrap is a space, and the marks above stand where a statement ends."""
    out, depth, fenced, gap = "", 0, False, ""
    for line in BREAK.sub("  \n", text).splitlines():
        quote = re.match(r"(?:\s*>)*", line)[0]; words = " ".join(line[len(quote):].split()); deeper = quote.count(">") > depth; fence = FENCE.match(words); block = not fenced and BLOCK.match(words)
        depth = quote.count(">"); fenced ^= bool(fence)
        if not words or RULE.fullmatch(words): gap = "\n\n"; continue
        if block or deeper or fence: gap = "\n\n"
        elif gap == " " and (fenced or NEW.match(TAG.sub("", words)) and not ONGOING.search(out)): gap = "\v"
        out += gap + words.removesuffix("\\")
        gap = "\n\n" if fence or block and words[0] == "#" else "\v" if fenced or line.endswith(("  ", "\\")) or "|" in words else " "
    return out
def claiming(text, name):
    """Sentences that say the hardware was checked, whatever words in them are emphasized and wherever a line ends. A list of wordings: it catches the usual ones,
    and there will always be others. So no hit does not mean that a text is true. What was checked stands in the records: `wired.py claim`."""
    text = EMPHASIS.sub("", blocks(text)); shown = EMPHASIS.sub("", LINK.sub(r"\1", TAG.sub("", text)))
    return wordings(text, name) or wordings(shown, name)   # first with the tags and links, so that taking them out can only find more
def wordings(text, name):
    lines = [0, *(m.end() for m in EDGE.finditer(text)), len(text)]; text = CLAUSE.sub(lambda m: m[0] if OPEN.search(text[:m.start()]) else m[1] + "\v", text)
    edges = [0, *(m.end() for m in EDGE.finditer(text)), len(text)]; text = text.replace("\v", " "); hits, end = [], 0
    def honest(m):
        before = text[max(m.start() - 80, *(e for e in edges if e <= m.start())):m.start()]
        if DENIAL.search(before): return True
        if m.re is CLAIM: part = not re.match("all|every|each", m[0], re.I) and PARTLY.search(before)   # "3 of 12 all checks" counts something else
        elif AHEAD.search(before): return True
        else: part = re.search(r"\b(\d+) of (?:the )?(\d+)\b", re.split(r"[.;:!?]", before)[-1] + m[0])
        return part and part[1] != part[2]
    # Every clause and every line for itself, so that an honest one cannot swallow the claim after it. Then the whole text: a claim may begin in a heading
    parts = [*zip(edges, edges[1:]), *zip(lines, lines[1:]), (0, len(text))]; found = {(m.start(), -m.end(), r is SAID): m for a, b in parts for r in (CLAIM, SAID) for m in r.finditer(text, a, b)}
    for _, m in sorted(found.items()):
        if m.start() >= end and not honest(m): hits.append(f"{name}: '{text[max(0, m.start() - 30):m.end()].strip()}'"); end = m.end()
    return hits
def claims(root=None):
    """claiming() for every public text."""
    hits = []
    for name in ("README.md", "STATUS.md", "qa/RESULTS.md", "qa/summary.json", "qa/summarize.py", "site/template.html"):
        f = (root or ROOT) / name; t = f.read_text(encoding="utf-8", errors="replace") if f.exists() else ""
        hits += claiming(t, name)
    return hits

def write(nn, checks): save(file(nn), {"module": nn, "checks": checks})
def find(nn, id_):
    checks = items(nn); hit = next((i for i in checks if i["id"] == id_), None)
    return checks, hit or sys.exit(f"no entry {id_} in {file(nn)}")
def fresh_id(nn, checks): return f"{nn}-W{max([int(i['id'].split('W')[1]) for i in checks], default=0) + 1:02}"

def main():
    p = argparse.ArgumentParser(usage=__doc__); s = p.add_subparsers(dest="cmd", required=True)
    def cmd(name, *args, **flags):
        c = s.add_parser(name)
        for a in args: c.add_argument(a, **({"nargs": "+", "choices": NEEDS} if a == "needs" else {"choices": ("passed", "failed")} if a == "outcome" else {"nargs": "?"} if a == "module?" else {}), **({"metavar": "NN"} if a == "module?" else {}))
        for f, o in flags.items(): c.add_argument(f"--{f}", **o)
    must = {"required": True}
    cmd("scan", "nn", write={"action": "store_true"}); cmd("add", "nn", "what", "needs"); cmd("sort", "nn", "id", "needs"); cmd("result", "nn", "id", "outcome", by=must, evidence=must)
    cmd("withdraw", "nn", "id", by=must, evidence=must); cmd("report", "nn", by=must, resolved={}, waive={}); cmd("list", "module?"); cmd("claim", "module?")
    a = p.parse_args(); nn = getattr(a, "nn", None) or getattr(a, "module?", None); all_ = [nn] if nn else modules()
    if nn: module_dir(nn)
    if hasattr(a, "by") and not outsider(a.by): sys.exit("the writer cannot sign this: a checker or Mike does")
    if a.cmd == "scan":
        checks = items(nn); known = {i.get("place") for i in checks}
        for place, text in places(nn).items():
            print("    " if place in known else "new ", place)
            if place not in known: checks.append({"id": fresh_id(nn, checks), "place": place, "what": text, "needs": [], "status": "waiting", "since": evidence.now()})
        gone = [i["id"] for i in checks if i.get("place") and i["place"] not in places(nn) and i["status"] == "waiting"]
        if gone: print("no longer in the text, withdraw or keep:", ", ".join(gone))
        if a.write and checks: write(nn, checks); print(f"{file(nn)}: {len(checks)} entries")
    elif a.cmd == "add":
        checks = items(nn); checks.append({"id": fresh_id(nn, checks), "what": a.what, "needs": a.needs, "status": "waiting", "since": evidence.now()}); write(nn, checks); print(checks[-1]["id"], "waits")
    elif a.cmd == "sort":
        checks, i = find(nn, a.id); before = asked(i); i["needs"] = a.needs; write(nn, checks)
        if i["status"] == "passed" and asked(i) != before: print(f"{a.id} asks for something else now: its pass no longer counts, check it again")
    elif a.cmd == "result":
        checks, i = find(nn, a.id); have = wiring() or sys.exit(f"NEEDS MIKE: {WORK}/bench.json does not say what is wired")
        if a.outcome == "passed" and lacking(i, have): sys.exit(f"NEEDS MIKE: {a.id} cannot have passed, the bench has no {', '.join(lacking(i, have))} (see {WORK}/bench.json)")
        i.update(status=a.outcome, by=a.by, evidence=a.evidence, source=evidence.fingerprint(nn), asked=asked(i), revision=evidence.git("rev-parse", "HEAD").strip(), when=evidence.now()); write(nn, checks); print(a.id, a.outcome)
    elif a.cmd == "withdraw":
        checks, i = find(nn, a.id)
        if i.get("place") in places(nn): sys.exit(f"{a.id}: the text still promises this ({i['place']})")
        if i["status"] == "failed" and a.by != "Mike": sys.exit(f"{a.id} failed: only Mike can withdraw it")
        i.update(status="withdrawn", by=a.by, evidence=a.evidence, when=evidence.now()); write(nn, checks)
    elif a.cmd == "report":
        path = ROOT / f"qa/bench/m{nn}.json"; old = load(path) or {}
        if a.waive and a.by != "Mike": sys.exit("only Mike can waive")
        if old.get("verdict") == "failed" and not a.resolved: sys.exit("the last verdict is 'failed'. Say what repaired it, with evidence: --resolved \"…\"")
        base = {**{k: old.get(k, []) for k in ("facts", "confirmed", "changed")}, "module": nn, "by": a.by, "when": evidence.now(), "source": evidence.fingerprint(nn), "revision": evidence.git("rev-parse", "HEAD").strip()}
        if a.resolved: base["resolved"] = a.resolved
        elif old.get("resolved"): base["resolved"] = old["resolved"]
        if a.waive: base.update(verdict="waived by Mike", waiver=a.waive)
        else:
            checks = [c for c in assess(nn, report={}) if c[0] != SIGNED]; base["verdict"] = verdict(checks)   # from the records alone: the old verdict must not judge itself
            if base["verdict"] == "incomplete": sys.exit("no verdict yet:\n" + "\n".join(f"  {c}: {d}" for c, s, d in checks if s not in ("ok", "deferred")))
        save(path, {**base, "not_checked": [f"{i['id']}: {i['what']}" for i in undone(items(nn), base["source"])]}); print(f"module {nn}: {base['verdict']}")
    elif a.cmd == "list":
        for n in all_:
            source = evidence.fingerprint(n) if items(n) else ""
            for i in items(n):
                how = {"failed": "FAILED", "again": "again", "waiting": "waits"}.get(standing(i, source))
                if how: print(f"{i['id']} {how} [{', '.join(i['needs']) or 'not sorted yet'}] {i.get('place', '')}\n      {i['what'][:160]}")
            known = {i.get("place") for i in items(n)}; new = [p for p in places(n) if p not in known]
            if new: print(f"m{n}: {len(new)} promises about the real Pi are not in the register yet")
    elif a.cmd == "claim":
        bad = [f"m{n}: {u}" for n in all_ for u in unproven(n)]
        print("\n".join(bad[:60])); print("NOT verified on hardware" if bad else "verified on hardware", f"({len(bad)} open points)" if bad else ""); sys.exit(1 if bad else 0)

if __name__ == "__main__": main()
