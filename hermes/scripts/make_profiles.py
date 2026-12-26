#!/usr/bin/env python3
"""Write config.yaml and SOUL.md for the six roles. Called by setup.sh; run again after changing a model here."""
import json, os, pathlib, subprocess
from common import ROOT
O, A = os.environ.get("OPENAI_ROUTE", "openai-codex"), os.environ.get("ANTHROPIC_ROUTE", "anthropic")
HOME = pathlib.Path(os.environ.get("HERMES_HOME", pathlib.Path.home() / ".hermes"))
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
for name, (provider, model, effort, about) in ROLES.items():
    folder = HOME / "profiles" / name
    if not folder.exists(): subprocess.run(["hermes", "profile", "create", name, "--no-skills", "--no-alias", "--description", about], check=True, stdout=subprocess.DEVNULL)
    student = name in ("course-luna", "course-haiku"); lead = name == "course-lead"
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
    (folder / "config.yaml").write_text("# Written by hermes/scripts/make_profiles.py. Change it there.\n" + json.dumps(cfg, indent=2) + "\n")   # JSON is valid YAML
    (folder / "SOUL.md").write_text(SOUL[name] + "\n")
    if student:
        env = folder / ".env"; keep = [l for l in (env.read_text().splitlines() if env.exists() else []) if not l.startswith("TERMINAL_SSH_")]
        env.write_text("\n".join(keep + ["TERMINAL_SSH_HOST=localhost", "TERMINAL_SSH_USER=student", f"TERMINAL_SSH_KEY={pathlib.Path.home()}/.ssh/coursebox"]) + "\n"); env.chmod(0o600)
    print(f"{name:16} {provider}/{model} ({effort})")
