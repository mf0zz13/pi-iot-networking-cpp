"""Paths and helpers shared by the course scripts. Every path can be changed with an environment variable."""
import json, os, pathlib, subprocess, sys
ROOT = pathlib.Path(__file__).resolve().parents[2]                       # the checkout this script lives in
WORK = pathlib.Path(os.environ.get("COURSE_WORK", pathlib.Path.home() / "course-work"))
TMP = pathlib.Path(os.environ.get("COURSE_TMP", WORK / "tmp"))           # not /tmp: on Raspberry Pi OS that is memory
BOX = pathlib.Path(os.environ.get("COURSE_BOX", "/srv/coursebox"))       # the only folder the student account can use
EXAM = WORK / "exam"                                                     # hidden tasks; students and writers never see it
BENCH = os.environ.get("COURSE_BENCH", "bench")                          # ssh name of the Pi with the breadboard
STUDENTS = ("luna", "haiku")
os.environ["COURSE_TMP"] = str(TMP); TMP.mkdir(parents=True, exist_ok=True)

def run(cmd, **kw):
    """Run a command, never raise: the caller decides what a failure means."""
    kw.setdefault("timeout", 3600)
    try: return subprocess.run([str(c) for c in cmd], capture_output=True, text=True, **kw)
    except subprocess.TimeoutExpired as e: return subprocess.CompletedProcess(cmd, 124, e.stdout or "", f"timed out after {kw['timeout']} s")

def module_dir(nn):
    hits = sorted((ROOT / "code").glob(f"m{nn}-*"))
    if not hits: sys.exit(f"no module {nn} in {ROOT}/code")
    return hits[0]

def load(path, default=None):
    path = pathlib.Path(path)
    return json.loads(path.read_text()) if path.exists() else default

def save(path, data):
    path = pathlib.Path(path); path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(data, indent=1, ensure_ascii=False) + "\n")
