#!/usr/bin/env python3
"""Check a findings file.   findings.py NN            validate and count
                            findings.py NN --open     list what is still open"""
import sys
from common import ROOT, load
KEYS = ("id", "severity", "where", "claim", "evidence", "status")
SEVERITY = ("blocker", "major", "minor"); STATUS = ("open", "fixed", "disputed", "closed")

def check(nn):
    """Return (problems with the file itself, findings)."""
    data = load(ROOT / f"qa/findings/m{nn}.json")
    if data is None: return [f"qa/findings/m{nn}.json is missing"], []
    items, bad, seen = data.get("findings", []), [], set()
    for i, f in enumerate(items):
        name = f.get("id", f"number {i + 1}")
        bad += [f"{name}: '{k}' is missing or empty" for k in KEYS if not str(f.get(k, "")).strip()]
        if f.get("severity") not in SEVERITY: bad.append(f"{name}: severity must be one of {SEVERITY}")
        if f.get("status") not in STATUS: bad.append(f"{name}: status must be one of {STATUS}")
        if name in seen: bad.append(f"{name}: used twice")
        if f.get("status") == "closed" and not str(f.get("closure_evidence", "")).strip(): bad.append(f"{name}: closed without closure_evidence")
        if f.get("status") == "closed" and f.get("closed_by") in (None, "", "course-writer"): bad.append(f"{name}: only a checker or Mike may close a finding")
        seen.add(name)
    if not data.get("checked"): bad.append("'checked' must list what was run or read, even when nothing was found")
    return bad, items

if __name__ == "__main__":
    nn = sys.argv[1]; bad, items = check(nn); left = [f for f in items if f.get("status") != "closed"]
    if "--open" in sys.argv:
        for f in left: print(f"{f['id']} [{f['severity']}, {f['status']}] {f['where']}: {f['claim']}")
    for b in bad: print("INVALID", b)
    print(f"module {nn}: {len(items)} findings, {len(left)} not closed, file {'INVALID' if bad else 'ok'}"); sys.exit(1 if bad else 0)
