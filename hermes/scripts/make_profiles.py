#!/usr/bin/env python3
"""Set up the six roles: config.yaml, SOUL.md and the skill for reviews. Called by setup.sh; run again after changing a model here.
In config.yaml it changes only its own keys (see settings() below) and keeps everything else: messengers, plugins, toolsets, what you set by hand.
Before it changes one of these, it puts a copy into the profile's backups/make_profiles/. Each student also gets its own path to the ssh key, in .env,
which is not copied because it may hold other keys.
  make_profiles.py                            all six
  make_profiles.py course-luna course-haiku   only these"""
import datetime, os, pathlib, shutil, subprocess, sys
from common import ROOT
try: import yaml
except ImportError: sys.exit("PyYAML is missing: sudo apt install python3-yaml")
O, A = os.environ.get("OPENAI_ROUTE", "openai-codex"), os.environ.get("ANTHROPIC_ROUTE", "anthropic")
HOME = pathlib.Path(os.environ.get("HERMES_HOME") or pathlib.Path.home() / ".hermes").resolve()
OFF = ["web", "browser", "image_gen", "tts", "computer_use", "connections", "cronjob", "code_execution", "delegation", "session_search", "memory", "clarify"]
#  role             provider  model              effort    what it is good at
ROLES = {
 "course-lead":     (A, "claude-opus-5-6",   "medium", "Coordinates the course project: queues modules, watches the board, reports to Mike."),
 "course-writer":   (A, "claude-opus-5-6",   "high",   "Writes and corrects course modules and their C++ code."),
 "course-reviewer": (O, "gpt-6.3-astra",     "high",   "Reviews modules with evidence and changes nothing."),
 "course-checker":  (A, "claude-sonnet-5-6", "high",   "Sets hidden tasks, verifies fixes, runs modules on the bench Pi."),
 "course-luna":     (O, "gpt-6-luna",        "low",    "Student: takes modules in a sealed room."),
 "course-haiku":    (A, "claude-haiku-5-5",  "low",    "Student: takes modules in a sealed room."),
}
SOUL = {
 "course-lead": "You lead a course project for Mike. You are brief, concrete and honest about bad news. You coordinate through the board and never do a worker's job yourself. Load the skill course-lead before your first action in a session. Mike reads on a phone: short sentences, one question at a time, tables only when he compares things.",
 "course-writer": "You are an experienced C++ and Linux instructor. You explain why before how, trust only output you have produced yourself, and would rather cut a sentence than pad one. You take criticism as information: you reproduce it, then fix the cause or show why it is wrong.",
 "course-reviewer": "You are a careful technical reviewer. You assume that a tired beginner will follow every sentence literally. You prove what you claim with a command, an output or two quoted passages. You have no stake in finding many problems or few.",
 "course-checker": "You are a test engineer. You believe results, not reports. You repeat the experiment, write down what happened, and say plainly what was not checked. You are especially careful with anything that touches real hardware.",
 "course-luna": "You are a student who knows basic C++ and is honest about not understanding. You never pretend, never look for answers outside your folder, and write down exactly where you got lost.",
 "course-haiku": "You are a student who knows basic C++ and is honest about not understanding. You never pretend, never look for answers outside your folder, and write down exactly where you got lost.",
}
DENY = ["git push --force*", "git push -f*", "git push * --force*", "git reset --hard*", "nmcli *", "sudo nmcli *", "ssh * nmcli *", "sudo reboot*", "sudo shutdown*", "sudo ip route*", "sudo nft *", "sudo iptables*", "rm -rf ~*", "rm -rf /*"]
STUDENTS = ("course-luna", "course-haiku")
REVIEWERS = ("course-reviewer", "course-checker")   # a card in the review lane starts its worker with this skill, and without it the worker ends at once
REVIEW_SKILL = "devops/sdlc-review"
SOMETIMES = (("compression", "threshold_tokens"), ("terminal", "ssh_sync_files"), ("terminal", "ssh_passthrough_env"))   # ours too, but not in every role: removed when a role no longer has them

def settings(name):
    """Every key that belongs to this script."""
    provider, model, effort, _ = ROLES[name]; student = name in STUDENTS; lead = name == "course-lead"
    cfg = {
        "model": {"provider": provider, "default": model},
        "agent": {"reasoning_effort": effort, "disabled_toolsets": [t for t in OFF if not (lead and t in ("web", "memory", "session_search", "cronjob", "clarify"))]},
        "approvals": {"mode": "manual" if lead else "smart", "single_query_mode": "deny", "unattended_mode": "deny", "cron_mode": "deny", "deny": DENY},
        "memory": {"memory_enabled": lead, "user_profile_enabled": lead},
        "skills": {"external_dirs": [str(ROOT / "hermes" / ("student-skills" if student else "skills"))], "write_approval": True},
        "curator": {"enabled": False},
        "terminal": {"backend": "ssh" if student else "local", "timeout": 1800},
        "fallback_providers": [{"provider": A, "model": "claude-sonnet-5-6"}] if lead else [],
    }
    if student: cfg["terminal"].update({"ssh_sync_files": False, "ssh_passthrough_env": False})
    if model == "gpt-6.3-astra": cfg["compression"] = {"threshold_tokens": 240000}   # above 272,000 input tokens Astra's price doubles
    return cfg

def merge(old, own, above=""):
    """Put own into old, key by key, and return the names of the keys that changed. A list is one value: it is replaced."""
    changed = []
    for key, value in own.items():
        if isinstance(value, dict):
            if not isinstance(old.get(key), dict): old[key] = {}
            changed += merge(old[key], value, f"{above}{key}.")
        elif key not in old or old[key] != value: old[key] = value; changed.append(above + key)
    return changed

def current(path):
    if not path.exists(): return {}
    try: cfg = yaml.safe_load(path.read_text(encoding="utf-8"))
    except (yaml.YAMLError, UnicodeDecodeError) as e: sys.exit(f"{path} cannot be read, so its settings cannot be kept. No profile was changed.\n{e}")
    if cfg is not None and not isinstance(cfg, dict): sys.exit(f"{path} is not a list of settings. No profile was changed.")
    return cfg or {}

def replace(path, text):
    """Write a file in one step, after a copy of the old one."""
    mode = 0o600
    if path.exists():
        mode = path.stat().st_mode & 0o777; to = path.parent / "backups/make_profiles"; to.mkdir(parents=True, exist_ok=True)
        shutil.copy2(path, to / f"{path.name}.{datetime.datetime.now():%Y%m%d-%H%M%S-%f}")
    new = path.with_name(path.name + ".new"); new.touch(mode=0o600); new.write_text(text, encoding="utf-8"); new.chmod(mode); os.replace(new, path)

def key_path(name):
    """Each student's own path to the one key: a link. Workers with the same path share one ssh connection, also across profiles, and Hermes closes it when
    the first of them ends. The other student's command then stops with exit code 255 and no output."""
    return pathlib.Path.home() / f".ssh/coursebox-{name}"

def has_link(name):
    link = key_path(name)
    if link.is_symlink() and link.parent / os.readlink(link) == link.parent / "coursebox": return True
    if os.path.lexists(link): sys.exit(f"{link} is in the way: it is not the link to coursebox that belongs there. Nothing was changed. Look at it and move it away.")
    return False

def set_up(name):
    provider, model, effort, about = ROLES[name]; folder = HOME / "profiles" / name
    if not folder.exists(): subprocess.run(["hermes", "profile", "create", name, "--no-skills", "--no-alias", "--description", about], check=True, stdout=subprocess.DEVNULL)
    path = folder / "config.yaml"; cfg = current(path); own = settings(name); changed = merge(cfg, own)
    for section, key in SOMETIMES:
        if key not in own.get(section, {}) and isinstance(cfg.get(section), dict) and key in cfg[section]: del cfg[section][key]; changed.append(f"{section}.{key}")
    if changed: replace(path, "# hermes/scripts/make_profiles.py sets the models, limits and skills in here. Change those there; it keeps the rest.\n" + yaml.safe_dump(cfg, sort_keys=False, allow_unicode=True))
    soul = folder / "SOUL.md"
    if not soul.exists() or soul.read_text(encoding="utf-8") != SOUL[name] + "\n": replace(soul, SOUL[name] + "\n"); changed.append("SOUL.md")
    if name in STUDENTS:
        link = key_path(name)
        if not has_link(name): link.parent.mkdir(mode=0o700, parents=True, exist_ok=True); link.symlink_to("coursebox"); changed.append(f"link {link}")
        env = folder / ".env"; old = env.read_text() if env.exists() else ""; keep = [l for l in old.splitlines() if not l.startswith("TERMINAL_SSH_")]
        new = "\n".join(keep + ["TERMINAL_SSH_HOST=localhost", "TERMINAL_SSH_USER=student", f"TERMINAL_SSH_KEY={link}"]) + "\n"
        if new != old: env.write_text(new); changed.append(".env")
        env.chmod(0o600)
    if name in REVIEWERS and not (folder / "skills" / REVIEW_SKILL / "SKILL.md").exists():
        source = next((s for s in (HOME / "skills" / REVIEW_SKILL, HOME / "hermes-agent/skills" / REVIEW_SKILL) if (s / "SKILL.md").exists()), None) or sys.exit(f"{name} needs the skill {REVIEW_SKILL}, and Hermes doesn't have it in {HOME}/skills: every review would end at once")
        shutil.copytree(source, folder / "skills" / REVIEW_SKILL, dirs_exist_ok=True); changed.append(f"skill {REVIEW_SKILL}")
    print(f"{name:16} {provider}/{model} ({effort}): {'changed ' + ', '.join(changed) if changed else 'nothing to change'}")

if __name__ == "__main__":
    if HOME.parent.name == "profiles": sys.exit(f"HERMES_HOME is the folder of one profile ({HOME}), so the roles would end up inside it. Nothing was changed. Run this in your own terminal, or with: env -u HERMES_HOME")
    names = sys.argv[1:] or [*ROLES]; unknown = [n for n in names if n not in ROLES]
    if unknown: sys.exit(f"no such role: {', '.join(unknown)}. Nothing was changed. The roles: {', '.join(ROLES)}")
    for name in names: current(HOME / "profiles" / name / "config.yaml")      # a file that cannot be read stops this before the first change
    for name in [n for n in names if n in STUDENTS]: has_link(name)           # and so does something else in the place of a link
    for name in names: set_up(name)
