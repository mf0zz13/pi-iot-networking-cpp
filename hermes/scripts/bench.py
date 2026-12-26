#!/usr/bin/env python3
"""Everything the agents may do on the bench Pi, and nothing else.
  bench.py facts             board, system, compiler, OpenSSL, I2C and GPIO devices
  bench.py baseline          build and test every module's solution on the bench Pi (no model needed). qa/bench/baseline.json is the
                             first run and is never overwritten: later ones go to $COURSE_WORK/baselines
  bench.py test NN           one module's solution, also with the memory checkers. Pretend hardware only (NK_SIM=1), so it needs no
                             wiring. Writes qa/bench/mNN-tests.json. Exit code 2: no verdict (connection, or a tool is missing)
  bench.py run NN PROGRAM [SECONDS] [ARGS…]   run a built demo or tutorial on the real pins and print its output
  bench.py i2c               which addresses answer on the breadboard's bus
  bench.py reboot            only if Mike put "reboot" in the allow list
Mike's settings live in $COURSE_WORK/bench.json, outside git:
  {"leds_wired": "2027-01-02", "sensor_wired": "2027-01-02", "allow": []}"""
import datetime, fcntl, re, shlex, sys, time
import evidence, wired
from common import BENCH, ROOT, WORK, load, module_dir, run, save
SSH = ["ssh", "-o", "BatchMode=yes", "-o", "ConnectTimeout=10", BENCH]; HOME = "course-bench"
def ssh(cmd, timeout=1800): return run([*SSH, cmd], timeout=timeout)
def must(r, what):
    if r.returncode: sys.exit(f"{what} failed (exit {r.returncode})\n{(r.stdout + r.stderr)[-3000:]}")
    return r.stdout

def alone():
    """All worktrees share one folder on the bench: whoever tests keeps the others out until the end."""
    f = open(WORK / "bench.lock", "w"); fcntl.flock(f, fcntl.LOCK_EX); return f

def build_root(nn):
    """One folder per version of the code, next to the code and not in it. Otherwise make can reuse a program built from another worktree's newer file."""
    mine = f"{nn}-{evidence.fingerprint(nn, 'code')[7:19]}"
    must(ssh(f"mkdir -p {HOME}/build && find {HOME}/build -mindepth 1 -maxdepth 1 -name '{nn}-*' ! -name {mine} -exec rm -rf {{}} +"), "clearing old builds"); return f"$HOME/{HOME}/build/{mine}"

def sync():
    must(ssh(f"mkdir -p {HOME}"), "reaching the bench Pi")
    must(run(["rsync", "-a", "--delete", "--exclude", "build", "--exclude", "__pycache__", f"{ROOT}/code/", f"{BENCH}:{HOME}/code/"]), "copying the code")

def facts():
    out = must(ssh("(tr -d '\\0' </proc/device-tree/model || echo 'not a Raspberry Pi') 2>/dev/null; echo; . /etc/os-release; echo $PRETTY_NAME; uname -srm; g++ --version | head -1; cmake --version | head -1; openssl version; free -m | awk '/Mem/{print $2\" MB memory\"}'; ls /dev/gpiochip* /dev/i2c-* 2>&1; id -nG; vcgencmd measure_temp 2>&1; vcgencmd get_throttled 2>&1; true"), "reading the facts")
    if "Raspberry Pi 4" not in out.splitlines()[0]: print("NOTE: the course is written for a Pi 4 Model B; this is:", out.splitlines()[0])
    return out

def test(nn, san=True, failed=lambda runs: None):
    """failed: called at once when a run fails, because whatever comes next may break."""
    name = module_dir(nn).name; result = {}; root = build_root(nn)
    for label, env in (("plain", ""), ("memory checkers", "SAN=1 "))[: 2 if san else 1]:
        t = time.time(); r = ssh(f"cd {HOME}/code && {env}NK_SIM=1 BUILD_ROOT={root} ./check.sh {nn} solution", 3600)
        state, why = ("no verdict", "the connection to the bench Pi broke") if r.returncode == 255 else evidence.outcome(r)
        result[label] = {"passed": state == "passed", "state": state, "seconds": round(time.time() - t), "tail": (r.stdout + r.stderr)[-2500:] if state == "failed" else "", **({"why": why, "tool_missing": bool(evidence.TOOL.search(r.stdout + r.stderr))} if state == "no verdict" else {})}
        print(f"{name:26} {label:16} {'FAILED' if state == 'failed' else state} in {result[label]['seconds']} s {result[label].get('why', '')}", flush=True)
        if state == "failed": failed(result)
    return result

def record(nn, runs, about):
    """Keep the result for the gate; False if there is none to keep. A failure always counts. Anything else counts only if the run finished, on a known board, with the code unchanged."""
    path = ROOT / f"qa/bench/m{nn}-tests.json"; old = load(path) or {}
    if not any(r["state"] == "failed" for r in runs.values()):
        why = ("the run did not finish" if any(r["state"] == "no verdict" and not r["tool_missing"] for r in runs.values()) else "nobody knows which board this was" if not about["board"]
               else "the code changed during the test" if evidence.fingerprint(nn, "code") != about["code"] else "")
        if why: print(f"nothing recorded: {why}"); return False
    if old.get("code") == about["code"]:                              # the same code failed here before, and this time that run gave no answer: the failure stands
        runs = {**runs, **{k: r for k, r in (old.get("runs") or {}).items() if r.get("state") == "failed" and (runs.get(k) or {}).get("state") not in ("passed", "failed")}}
    save(path, {"module": nn, "when": evidence.now(), **about, "board": about["board"] or "unknown", "hardware": "pretend (NK_SIM=1)", "runs": runs}); return True

def board():
    """None if the Pi does not say. Asked before the tests, so that a connection lost afterwards takes no result with it."""
    r = ssh("tr -d '\\0' </proc/device-tree/model")
    if r.returncode: print(f"reading the board's name failed (exit {r.returncode}): a failure will count all the same, a pass will not", flush=True)
    return r.stdout.strip() if r.returncode == 0 else None

if __name__ == "__main__":
    a = sys.argv[1:]; cmd = a[0] if a else ""
    if cmd == "facts": print(facts())
    elif cmd == "i2c":
        if not (wired.wiring() or {}).get("sensor"): sys.exit("NEEDS MIKE: the sensor is not marked as wired in $COURSE_WORK/bench.json")
        print(must(ssh("i2cdetect -y 1"), "i2cdetect"))
    elif cmd == "baseline":
        lock = alone(); sync(); first = ROOT / "qa/bench/baseline.json"; target = WORK / f"baselines/{evidence.now()}.json" if first.exists() else first
        out = {"when": datetime.date.today().isoformat(), "facts": facts().splitlines(), "modules": {}}
        for d in sorted((ROOT / "code").glob("m[0-9][0-9]-*")):
            out["modules"][d.name[1:3]] = test(d.name[1:3], san=False); save(target, out)
        bad = [n for n, m in out["modules"].items() if not m["plain"]["passed"]]; print(target); print("failed on the Pi:", ", ".join(bad) or "none"); sys.exit(1 if bad else 0)
    elif cmd == "test" and len(a) == 2:
        lock = alone(); about = {"revision": evidence.git("rev-parse", "HEAD").strip(), "code": evidence.fingerprint(a[1], "code")}; sync(); about["board"] = board()
        r = test(a[1], failed=lambda runs: record(a[1], runs, about)); kept = record(a[1], r, about); [print(v["tail"]) for v in r.values() if v["tail"]]; print(wired.write_block(), end="")
        states = {v["state"] for v in r.values()}; sys.exit(1 if "failed" in states else 2 if "no verdict" in states or not kept else 0)
    elif cmd == "run" and len(a) >= 3:
        nn, prog = a[1], a[2]; secs = int(a[3]) if len(a) > 3 and a[3].isdigit() else 20; args = a[4:] if len(a) > 3 and a[3].isdigit() else a[3:]
        if not re.fullmatch(r"[A-Za-z0-9_]+", prog): sys.exit("PROGRAM is the name of a built program, such as lab_bench_check")
        if not (load(WORK / "bench.json") or {}).get("leds_wired"): sys.exit("NEEDS MIKE: the breadboard is not marked as wired in $COURSE_WORK/bench.json")
        lock = alone(); sync(); name = module_dir(nn).name; pins = f"{build_root(nn)}/pins"
        must(ssh(f"cd {HOME}/code && mkdir -p {pins} && {{ cmake -S {name} -B {pins} -DLAB=solution && cmake --build {pins} -j2; }} >{pins}/log 2>&1 || {{ tail -20 {pins}/log; exit 1; }}"), "building")
        r = ssh(f"cd {HOME}/code && timeout -s INT {secs} {pins}/{prog} {' '.join(map(shlex.quote, args))}", secs + 60)
        print(r.stdout + r.stderr); print(f"[exit {r.returncode}{', stopped after ' + str(secs) + ' s' if r.returncode == 124 else ''}]")
    elif cmd == "reboot":
        if "reboot" not in (load(WORK / "bench.json") or {}).get("allow", []): sys.exit("NEEDS MIKE: rebooting the bench Pi is not in the allow list of $COURSE_WORK/bench.json")
        ssh("sudo systemctl reboot"); time.sleep(20)
        for _ in range(30):
            if ssh("uptime -s", 15).returncode == 0: print("back after a reboot:", ssh("uptime -s").stdout.strip()); break
            time.sleep(10)
        else: sys.exit("the bench Pi did not come back within 5 minutes")
    else: sys.exit(__doc__)
