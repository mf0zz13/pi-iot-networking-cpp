"""Ask Gemini, through its program agy, behind a wall that the kernel builds. Shared by second_reader.py and visuals.py.
Every end without an answer is NoAnswer: not signed in, limit reached, timeout, bad JSON, … That is never a verdict on the module."""
import io, json, os, pathlib, re, subprocess, sys, tarfile, tempfile
from common import ROOT, TMP, WORK, run
HOME = pathlib.Path.home(); AGY = HOME / ".local/bin/agy"
MODEL = "gemini-helium-xhigh"      # both jobs. WORKFLOW.md has the test that decided it

class NoAnswer(Exception):
    def __init__(self, why, detail=""): super().__init__(why); self.detail = detail.strip()[-600:]
def give_up(who, e, rest):
    if e.detail: print(e.detail, file=sys.stderr)
    print(f"{who}: no answer, {e}. {rest}", file=sys.stderr); sys.exit(2)

# agy's own --sandbox is not a wall. In a test on 26 December 2026 (agy 1.6.4) it read a file outside its folder with its file tool, and ran cat outside the sandbox by
# setting BypassSandbox, both without asking. Hidden tasks and keys lie on this machine. So the kernel closes it off: agy gets a file system in which
# only the system's programs, its own sign-in and the exported module exist, its own process list, and none of our environment variables.
WALL = r"""set -eu
new=$1 room=$2 home=$3 agy=$4 uid=$5 gid=$6; shift 6
mount -t tmpfs tmpfs "$new"; cd "$new"
mkdir -p usr etc proc dev/pts dev/shm tmp module old ".$home/.gemini" ".$(dirname "$agy")"
for d in bin sbin lib lib64; do [ ! -L "/$d" ] || cp -P "/$d" "$d"; done
mount --rbind /usr usr; mount --rbind /etc etc; mount -t proc proc proc
dns=$(readlink -f /etc/resolv.conf); case $dns in /run/*) mkdir -p ".$(dirname "$dns")"; : > ".$dns"; mount --bind "$dns" ".$dns";; esac
for d in null zero full random urandom; do : > "dev/$d"; mount --bind "/dev/$d" "dev/$d"; done
mount -t devpts -o newinstance,ptmxmode=0666 devpts dev/pts; ln -s pts/ptmx dev/ptmx; ln -s /proc/self/fd dev/fd
: > ".$agy"; mount --bind -o ro "$agy" ".$agy"
mount --bind "$home/.gemini" ".$home/.gemini"
[ ! -d "$home/.gemini/config" ] || mount --bind -o ro "$home/.gemini/config" ".$home/.gemini/config"   # no hooks or settings for the next session
mount --bind "$room" module
pivot_root . old; cd /; umount -l /old; rmdir /old
exec unshare --user --map-user="$uid" --map-group="$gid" --wd=/module -- "$@"
"""

def closed_off(place, cmd, seconds):
    """Run cmd behind the wall. place holds module/ (its folder there: /module) and an empty new/."""
    # The bus address leads nowhere on purpose. Without one, agy 1.6.4 doesn't find its sign-in file; the real bus would be a door: programs can be started through it
    env = {"HOME": str(HOME), "USER": os.environ.get("USER", ""), "PATH": "/usr/bin:/usr/sbin", "LANG": "C.UTF-8", "TERM": "dumb", "DBUS_SESSION_BUS_ADDRESS": "unix:path=/nonexistent"}
    return run(["unshare", "--map-root-user", "--mount", "--pid", "--fork", "--kill-child", "sh", "-c", WALL, "wall", place / "new", place / "module", HOME, AGY, os.getuid(), os.getgid(), *cmd],
               env=env, stdin=subprocess.DEVNULL, timeout=seconds)

def ready(place):
    """NoAnswer if agy could see more than it should, or is not signed in."""
    if not AGY.exists(): raise NoAnswer(f"agy is not installed ({AGY})")
    if not (HOME / ".gemini").is_dir(): raise NoAnswer("not signed in: run agy once")
    r = closed_off(place, ["sh", "-c", 'for p; do [ ! -e "$p" ] || { echo "$p is visible"; exit 1; }; done', "look", ROOT, WORK, HOME / ".ssh", HOME / ".hermes", "/old"], 60)
    if r.returncode: raise NoAnswer("its folder cannot be closed off on this system, so it must not run", r.stdout + r.stderr)
    r = closed_off(place, [AGY, "models"], 60)
    if r.returncode: explain(r, {})

def explain(r, reply):
    """agy ended without an answer. Its words decide which kind of end it was."""
    said = f"{reply.get('error') or ''}\n{r.stderr}" + ("" if reply else r.stdout)
    if r.returncode == 124 or reply.get("finished_reason") == "print_timeout": raise NoAnswer("timeout", said)
    if re.search(r"quota|RESOURCE_EXHAUSTED|\b429\b|(usage|rate|hour|weekly) limit|limit reached|out of \w* ?credits", said, re.I): raise NoAnswer("limit reached", said)
    if re.search(r"authenticat|sign(ed)? in|log(ged)? in", said, re.I): raise NoAnswer("not signed in: run agy once", said)
    raise NoAnswer(f"agy failed ({r.returncode})", said)

def export(nn, room):
    """Only these folders, as committed. git archive cannot take anything along that is outside them or not in the repository."""
    wanted = {nn: [], f"{int(nn) - 1:02}": []}
    for path in run(["git", "-C", ROOT, "ls-tree", "--name-only", "HEAD", "content/", "code/"]).stdout.splitlines():
        m = re.fullmatch(r"content/m(\d\d)|code/m(\d\d)-.*", path)
        if m and (m[1] or m[2]) in wanted: wanted[m[1] or m[2]].append(path)
    if len(wanted[nn]) < 2: sys.exit(f"module {nn} has no content/m{nn} and code/m{nn}-… in the last commit of {ROOT}")
    paths = sorted(sum(wanted.values(), []))
    r = run(["git", "-C", ROOT, "archive", "--format=tar", "HEAD", "--", *paths], text=False)
    if r.returncode: sys.exit(f"git archive failed: {r.stderr.decode(errors='replace')}")
    try:
        with tarfile.open(fileobj=io.BytesIO(r.stdout)) as tar: tar.extractall(room, filter="data")
    except tarfile.FilterError as e: raise NoAnswer("a link in the module leads out of its folder", str(e))
    if run(["git", "-C", ROOT, "status", "--porcelain", "--", *paths]).stdout.strip(): print("note: uncommitted changes in these modules are not read", file=sys.stderr)
    return paths, any(p.startswith("content/") for p in wanted[f"{int(nn) - 1:02}"])

def ask(place, model, minutes, prompt, schema):
    """agy's whole reply. The answer in it, under "structured_output", is only what arrived: the caller checks its shape."""
    seconds = max(1, round(minutes * 60))
    r = closed_off(place, [AGY, "--no-server", "--sandbox", "--model", model, "--output-format", "json", "--json-schema", json.dumps(schema), "--print-timeout", f"{seconds}s", "--print", prompt], seconds + min(60, seconds))
    try: reply = json.loads(r.stdout)
    except ValueError: reply = None
    if r.returncode or isinstance(reply, dict) and reply.get("status") != "SUCCESS": explain(r, reply if isinstance(reply, dict) else {})
    if not isinstance(reply, dict): raise NoAnswer("bad JSON: agy's output cannot be read", r.stdout)
    return reply

def check():
    """Is agy signed in, and can it be closed off? No model call."""
    with tempfile.TemporaryDirectory(dir=TMP, prefix="gemini-check-") as d:
        for n in ("module", "new"): (pathlib.Path(d) / n).mkdir()
        ready(pathlib.Path(d))
