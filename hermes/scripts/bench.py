#!/usr/bin/env python3
"""Everything the agents may do on the bench Pi, and nothing else.
  bench.py facts             board, system, compiler, OpenSSL, I2C and GPIO devices
  bench.py baseline          build and test every module's solution on the bench Pi (no model needed)
  bench.py test NN           one module's solution, also with the memory checkers
  bench.py run NN PROGRAM [SECONDS] [ARGS…]   run a built demo or tutorial on the real pins and print its output
  bench.py i2c               which addresses answer on the breadboard's bus
  bench.py reboot            only if Mike put "reboot" in the allow list
Mike's settings live in $COURSE_WORK/bench.json, outside git:
  {"leds_wired": "2027-01-02", "sensor_wired": "2027-01-02", "allow": []}"""
import datetime, re, shlex, sys, time
from common import BENCH, ROOT, WORK, load, module_dir, run, save
SSH = ["ssh", "-o", "BatchMode=yes", "-o", "ConnectTimeout=10", BENCH]; HOME = "course-bench"
def ssh(cmd, timeout=1800): return run([*SSH, cmd], timeout=timeout)
def must(r, what):
    if r.returncode: sys.exit(f"{what} failed (exit {r.returncode})\n{(r.stdout + r.stderr)[-3000:]}")
    return r.stdout

def sync():
    must(ssh(f"mkdir -p {HOME}"), "reaching the bench Pi")
    must(run(["rsync", "-a", "--delete", "--exclude", "build", "--exclude", "__pycache__", f"{ROOT}/code/", f"{BENCH}:{HOME}/code/"]), "copying the code")

def facts():
    out = must(ssh("(tr -d '\\0' </proc/device-tree/model || echo 'not a Raspberry Pi') 2>/dev/null; echo; . /etc/os-release; echo $PRETTY_NAME; uname -srm; g++ --version | head -1; cmake --version | head -1; openssl version; free -m | awk '/Mem/{print $2\" MB memory\"}'; ls /dev/gpiochip* /dev/i2c-* 2>&1; id -nG; vcgencmd measure_temp 2>&1; vcgencmd get_throttled 2>&1; true"), "reading the facts")
    if "Raspberry Pi 4" not in out.splitlines()[0]: print("NOTE: the course is written for a Pi 4 Model B; this is:", out.splitlines()[0])
    return out

def test(nn, san=True):
    name = module_dir(nn).name; result = {}
    for label, env in (("plain", ""), ("memory checkers", "SAN=1 "))[: 2 if san else 1]:
        t = time.time(); r = ssh(f"cd {HOME}/code && {env}NK_SIM=1 BUILD_ROOT=build ./check.sh {nn} solution", 3600)
        result[label] = {"passed": r.returncode == 0, "seconds": round(time.time() - t), "tail": "" if r.returncode == 0 else (r.stdout + r.stderr)[-2500:]}
        print(f"{name:26} {label:16} {'passed' if r.returncode == 0 else 'FAILED'} in {result[label]['seconds']} s", flush=True)
    return result

if __name__ == "__main__":
    a = sys.argv[1:]; cmd = a[0] if a else ""
    if cmd == "facts": print(facts())
    elif cmd == "i2c": print(must(ssh("i2cdetect -y 1"), "i2cdetect"))
    elif cmd == "baseline":
        sync(); out = {"when": datetime.date.today().isoformat(), "facts": facts().splitlines(), "modules": {}}
        for d in sorted((ROOT / "code").glob("m[0-9][0-9]-*")):
            out["modules"][d.name[1:3]] = test(d.name[1:3], san=False); save(ROOT / "qa/bench/baseline.json", out)
        bad = [n for n, m in out["modules"].items() if not m["plain"]["passed"]]; print("failed on the Pi:", ", ".join(bad) or "none"); sys.exit(1 if bad else 0)
    elif cmd == "test" and len(a) == 2:
        sync(); r = test(a[1]); [print(v["tail"]) for v in r.values() if v["tail"]]; sys.exit(0 if all(v["passed"] for v in r.values()) else 1)
    elif cmd == "run" and len(a) >= 3:
        nn, prog = a[1], a[2]; secs = int(a[3]) if len(a) > 3 and a[3].isdigit() else 20; args = a[4:] if len(a) > 3 and a[3].isdigit() else a[3:]
        if not re.fullmatch(r"[A-Za-z0-9_]+", prog): sys.exit("PROGRAM is the name of a built program, such as lab_bench_check")
        if not (load(WORK / "bench.json") or {}).get("leds_wired"): sys.exit("NEEDS MIKE: the breadboard is not marked as wired in $COURSE_WORK/bench.json")
        sync(); name = module_dir(nn).name
        must(ssh(f"cd {HOME}/code && cmake -S {name} -B build/bench-{name} -DLAB=solution >/dev/null && cmake --build build/bench-{name} -j2 2>&1 | tail -5"), "building")
        r = ssh(f"cd {HOME}/code && timeout -s INT {secs} ./build/bench-{name}/{prog} {' '.join(map(shlex.quote, args))}", secs + 60)
        print(r.stdout + r.stderr); print(f"[exit {r.returncode}{', stopped after ' + str(secs) + ' s' if r.returncode == 124 else ''}]")
    elif cmd == "reboot":
        if "reboot" not in (load(WORK / "bench.json") or {}).get("allow", []): sys.exit("NEEDS MIKE: rebooting the bench Pi is not in the allow list of $COURSE_WORK/bench.json")
        ssh("sudo systemctl reboot"); time.sleep(20)
        for _ in range(30):
            if ssh("uptime -s", 15).returncode == 0: print("back after a reboot:", ssh("uptime -s").stdout.strip()); break
            time.sleep(10)
        else: sys.exit("the bench Pi did not come back within 5 minutes")
    else: sys.exit(__doc__)
