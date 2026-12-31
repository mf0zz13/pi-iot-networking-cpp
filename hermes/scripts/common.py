"""Paths and helpers shared by the course scripts. Every path can be changed with an environment variable."""
import json, os, pathlib, subprocess, sys
ROOT = pathlib.Path(os.environ.get("COURSE_ROOT") or pathlib.Path(__file__).resolve().parents[2]).resolve()   # the checkout to examine: normally the one this script lives in
WORK = pathlib.Path(os.environ.get("COURSE_WORK", pathlib.Path.home() / "course-work"))
TMP = pathlib.Path(os.environ.get("COURSE_TMP", WORK / "tmp"))           # not /tmp: on Raspberry Pi OS that is memory
BOX = pathlib.Path(os.environ.get("COURSE_BOX", "/srv/coursebox"))       # the only folder the student account can use
EXAM = WORK / "exam"                                                     # hidden tasks; students and writers never see it
BENCH = os.environ.get("COURSE_BENCH", "bench")                          # ssh name of the Pi with the breadboard
STUDENTS = ("luna", "haiku")
PROFILES = pathlib.Path(os.environ.get("COURSE_PROFILES", pathlib.Path.home() / ".hermes/profiles"))   # their session logs: course-<who>/state.db
TMP = pathlib.Path(os.path.abspath(TMP))
if any((p / ".git").exists() for p in (TMP.resolve(), *TMP.resolve().parents)):   # builds in a checkout end up in commits and on the bench Pi
    sys.exit(f"COURSE_TMP ({TMP}) is inside a git checkout. Builds belong outside: set it as in hermes/settings.sh")
os.environ["COURSE_TMP"] = str(TMP); TMP.mkdir(parents=True, exist_ok=True)

def run(cmd, **kw):
    """Run a command, never raise: the caller decides what a failure means. text=False gives the output as bytes."""
    kw.setdefault("timeout", 3600); kw.setdefault("text", True); text = lambda t: t.decode(errors="replace") if isinstance(t, bytes) else t or ""   # after a timeout it is bytes
    try: return subprocess.run([str(c) for c in cmd], capture_output=True, **kw)
    except subprocess.TimeoutExpired as e: return subprocess.CompletedProcess(cmd, 124, text(e.stdout), f"timed out after {kw['timeout']} s")

def module_dir(nn):
    hits = sorted((ROOT / "code").glob(f"m{nn}-*"))
    if not hits: sys.exit(f"no module {nn} in {ROOT}/code")
    return hits[0]

def load(path, default=None):
    path = pathlib.Path(path)
    return json.loads(path.read_text(encoding="utf-8")) if path.exists() else default

def save(path, data):
    path = pathlib.Path(path); path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(data, indent=1, ensure_ascii=False) + "\n", encoding="utf-8")
