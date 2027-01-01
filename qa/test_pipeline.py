#!/usr/bin/env python3
"""Do the second reader, the order of the cards, the board's warnings, the profiles and the preflight behave?
  python3 qa/test_pipeline.py             all tests, about a minute on the studio Pi
  python3 qa/test_pipeline.py Reader      one class
  SCRIPTS=/path/to/hermes/scripts python3 qa/test_pipeline.py      test another version of the scripts
Everything happens in an invented home folder with an invented course. agy, hermes and ssh are replaced by small programs, so no model is asked and no
real profile is touched. The wall around agy is the real one: the invented agy looks around in there and writes down what it could see."""
import json, os, pathlib, re, shutil, subprocess, sys, tempfile, unittest
import yaml
REPO = pathlib.Path(__file__).resolve().parent.parent
SCRIPTS = pathlib.Path(os.environ.get("SCRIPTS", REPO / "hermes/scripts")).resolve()
TMP = pathlib.Path(os.environ.get("COURSE_TMP", pathlib.Path.home() / "course-work/tmp"))
LESSON = "# Sockets\n\nA datagram arrives whole\nor not at all.\n\n    CHECK(waited < 1200ms);\n"
COURSE = {
    "content/m88/01.md": "too old\n", "code/m88-old/a.cpp": "", "content/m89/01.md": "# Before\n", "code/m89-before/a.cpp": "// before\n",
    "content/m90/01.md": LESSON, "content/m90/quiz.json": "[]\n", "code/m90-demo/lab/test.cpp": "// line one\nCHECK(waited < 1200ms);\n", "content/m91/01.md": "later\n", "code/m91-later/a.cpp": "",
    "qa/findings/m90.json": "{}\n", "qa/students/m90-luna.json": "{}\n", "README.md": "# Demo\n", "code/netkit/x.hpp": "",
    "hermes/BACKLOG.json": json.dumps({"items": [{"module": "90", "kind": "audit", "focus": ""}]}),
}
AGY = """#!/usr/bin/env python3
import json, os, pathlib, sys, time
g = pathlib.Path.home() / ".gemini"; s = json.loads((g / "scenario.json").read_text())
if sys.argv[1:] == ["models"]:
    if s.get("signed_out"): sys.exit("Error: Please sign in to view available models. Launch the CLI without arguments to sign in.")
    print("gemini"); sys.exit()
(g / "seen.json").write_text(json.dumps({"argv": sys.argv[1:], "env": dict(os.environ), "cwd": os.getcwd(), "files": sorted(str(p.relative_to("/module")) for p in pathlib.Path("/module").rglob("*") if not p.is_dir()),
    "visible": [p for p in s["look"] if os.path.exists(p)], "home": sorted(os.listdir(pathlib.Path.home())), "top": sorted(os.listdir("/")), "processes": len([p for p in os.listdir("/proc") if p.isdigit()])}))
time.sleep(s.get("sleep", 0)); print(s.get("out", "")); print(s.get("err", ""), file=sys.stderr); sys.exit(s.get("exit", 0))
"""
# runs.json holds the board; a profile can answer unless it is asked for a skill that it lacks. Like the real one it prints the question first
HERMES = """#!/usr/bin/env python3
import json, os, pathlib, sys
here = pathlib.Path(__file__).resolve().parent.parent; a = sys.argv[1:]
if a[:2] == ["profile", "create"]: (pathlib.Path(os.environ["HERMES_HOME"]) / "profiles" / a[2]).mkdir(parents=True); sys.exit()
if a[:1] == ["kanban"]:
    if a[3] == "create":      # numbers the cards in the order in which they come, and keeps what it was asked for
        log = here / "created.json"; made = json.loads(log.read_text()) if log.exists() else []; made.append(a[4:]); log.write_text(json.dumps(made)); print(json.dumps({"id": f"t_{len(made)}"})); sys.exit()
    board = json.loads((here / "board.json").read_text())
    if a[3] == "list": print(json.dumps([c for c in board["cards"]])); sys.exit()
    if a[3] == "runs":
        if a[4] == "t_broken": sys.exit("database is locked")
        print(json.dumps([{"id": i, "outcome": o} for i, o in enumerate(board["runs"].get(a[4], []))])); sys.exit()
if a[:1] == ["-p"]:
    print("Query: " + a[a.index("-q") + 1]); profile = here / "home/.hermes/profiles" / a[1]
    if (profile / "silent").exists(): sys.exit()
    if "-s" in a and not (profile / "skills/devops" / a[a.index("-s") + 1]).exists(): print("Hermes couldn't start the model connection: unknown_skill."); sys.exit(1)
    print("42")
"""

def write(root, files):
    for name, text in files.items(): p = root / name; p.parent.mkdir(parents=True, exist_ok=True); p.write_text(text)

class Home(unittest.TestCase):
    def setUp(self):
        TMP.mkdir(parents=True, exist_ok=True); self.dir = pathlib.Path(tempfile.mkdtemp(dir=TMP, prefix="pipeline-test-")).resolve(); self.addCleanup(shutil.rmtree, self.dir)
        self.home, self.course, self.work = self.dir / "home", self.dir / "course", self.dir / "work"; self.gemini = self.home / ".gemini"; self.record = self.work / "second-reader/m90.json"
        write(self.course, COURSE); write(self.work, {"exam/m90/hidden_test.cpp": "// secret test\n", "exam/m90/task.md": "secret task\n"})
        write(self.home, {".local/bin/agy": AGY, ".gemini/config/config.json": "{}", ".ssh/id": "secret key\n", ".hermes/.env": "secret\n"}); write(self.dir, {"bin/hermes": HERMES, "bin/ssh": "#!/bin/sh\nexit 255\n"})
        for p in (self.home / ".local/bin/agy", self.dir / "bin/hermes", self.dir / "bin/ssh"): p.chmod(0o755)
        keep = {k: v for k, v in os.environ.items() if not k.startswith(("COURSE_", "GIT_", "HERMES_"))}
        self.env = {**keep, "HOME": str(self.home), "PATH": f"{self.dir}/bin:{os.environ['PATH']}", "COURSE_ROOT": str(self.course), "COURSE_WORK": str(self.work), "COURSE_TMP": str(self.work / "tmp"), "COURSE_BOX": str(self.dir / "box"),
                    "ANTHROPIC_API_KEY": "secret in the environment", "PYTHONDONTWRITEBYTECODE": "1", "GIT_AUTHOR_NAME": "t", "GIT_AUTHOR_EMAIL": "t@example.invalid", "GIT_COMMITTER_NAME": "t", "GIT_COMMITTER_EMAIL": "t@example.invalid"}
        self.do("git", "init", "-q", "-b", "main"); self.commit()
    def do(self, *cmd, code=0, seconds=300, **env):
        r = subprocess.run([str(c) for c in cmd], cwd=self.course, env={**self.env, **env}, capture_output=True, text=True, timeout=seconds); r.all = r.stdout + r.stderr
        if code is not None: self.assertEqual(r.returncode, code, r.all)
        return r
    def commit(self): self.do("git", "add", "."); self.do("git", "commit", "-qm", "course")
    def script(self, name, *args, **kw): return self.do(sys.executable, SCRIPTS / name, *args, **kw)

class Reader(Home):
    def finding(self, *quotes, **more): return {"severity": "minor", "claim": "it is wrong", "why": "because", "quotes": [{"file": f, "line": n, "text": t} for f, n, t in quotes], **more}
    def reply(self, *findings, **more): return json.dumps({"status": "SUCCESS", "duration_seconds": 5, "usage": {"total_tokens": 7}, "structured_output": {"files_read": ["content/m90/01.md"], "findings": list(findings)}, **more})
    def read(self, code=0, *args, **scenario):
        look = [self.course, self.work, self.work / "exam/m90/task.md", self.home / ".ssh", self.home / ".hermes", self.dir / "bin", pathlib.Path.home() / ".ssh", "/srv", "/old", "/run/user", REPO]
        write(self.gemini, {"scenario.json": json.dumps({"look": [str(p) for p in look], **scenario})}); return self.script("second_reader.py", "90", *args, code=code)
    def seen(self): return json.loads((self.gemini / "seen.json").read_text())
    def refuses(self, why, **scenario):
        write(self.work, {"second-reader/m90.json": "an old answer"}); r = self.read(2, **scenario)
        self.assertIn(why, r.stderr.splitlines()[-1]); self.assertFalse(self.record.exists(), "the old answer would pass for a new one"); return r

    def test_an_answer_is_recorded_with_its_model_and_version(self):
        self.read(out=self.reply(self.finding(("content/m90/01.md", 3, "A datagram arrives whole or not at all.")))); a = json.loads(self.record.read_text())
        self.assertEqual((a["model"], a["usage"], a["revision"]), ("gemini-helium-xhigh", {"total_tokens": 7}, self.do("git", "rev-parse", "HEAD").stdout.strip()))
        self.assertTrue(a["findings"][0]["quote_ok"]); self.assertEqual(a["findings"][0]["quotes"][0]["found_at"], [3])
    def test_agy_gets_the_options_that_the_card_asks_for(self):
        self.read(out=self.reply()); a = self.seen()["argv"]; self.assertIn("--sandbox", a); self.assertNotIn("--dangerously-skip-permissions", a)
        for option, value in (("--model", "gemini-helium-xhigh"), ("--output-format", "json"), ("--print-timeout", "900s")): self.assertEqual(a[a.index(option) + 1], value)
        self.assertEqual(json.loads(a[a.index("--json-schema") + 1])["type"], "object")
    def test_a_false_quote_is_marked(self):
        self.read(out=self.reply(self.finding(("content/m90/01.md", 3, "A datagram arrives in halves")), self.finding(("content/m90/quiz.json", 3, "A datagram arrives whole")), self.finding(("content/m90/none.md", 1, "x")),
                                 self.finding(("content/m90/01.md", 1, "# Sockets"), ("content/m90/01.md", 1, "not there")), self.finding(("../../../../../../etc/passwd", 1, "root")), self.finding(("content/m90/01.md", 1, "  ")), self.finding(("/module/content/m90/01.md", 1, "# Sockets"))))
        self.assertEqual([f["quote_ok"] for f in json.loads(self.record.read_text())["findings"]], [False] * 6 + [True])
    def test_a_wrong_line_number_is_corrected(self):
        r = self.read(out=self.reply(self.finding(("code/m90-demo/lab/test.cpp", 129, "CHECK(waited < 1200ms);")))); self.assertIn("says line 129, stands on 2", r.stdout)
    def test_limit_reached(self):
        for words in ("Model quota reached. Resets in 3 hours.", "5-hour usage limit reached", "RESOURCE_EXHAUSTED (code 429)"): self.refuses("limit reached", exit=1, out=json.dumps({"status": "ERROR", "error": words, "finished_reason": "error"}))
    def test_timeout(self): self.refuses("timeout", exit=3, out=json.dumps({"status": "ERROR", "error": "print timeout after 2s with the turn still in progress", "finished_reason": "print_timeout"}))
    def test_an_agy_that_hangs_is_ended(self):
        write(self.gemini, {}); r = self.read(2, "--minutes", "0.03", sleep=120, out=self.reply()); self.assertIn("no answer, timeout", r.stderr); self.assertFalse(self.record.exists())
    def test_bad_json(self):
        self.refuses("bad JSON", out="Here are my findings:"); self.refuses("bad JSON", out="[]"); self.refuses("bad JSON", out=json.dumps({"status": "SUCCESS", "response": "all fine"}))
        self.refuses("bad JSON: finding 1 has no quote", out=self.reply(self.finding())); self.refuses("bad JSON: finding 1 lacks", out=self.reply(self.finding(("a", 1, "b"), severity="huge")))
    def test_not_signed_in(self):
        self.refuses("not signed in", signed_out=True); self.assertFalse((self.gemini / "seen.json").exists())
        self.refuses("not signed in", exit=1, out=json.dumps({"status": "ERROR", "error": "authentication failed or timed out"}))
    def test_any_other_end_is_no_answer_either(self): self.refuses("agy failed (1)", exit=1, err="panic"); (self.home / ".local/bin/agy").unlink(); self.refuses("not installed")

    def test_the_export_holds_the_module_and_the_one_before_it_and_nothing_else(self):
        write(self.course, {"content/m90/draft.md": "not committed"}); r = self.read(out=self.reply()); files = self.seen()["files"]; self.assertIn("uncommitted", r.stderr)
        self.assertEqual(files, ["code/m89-before/a.cpp", "code/m90-demo/lab/test.cpp", "content/m89/01.md", "content/m90/01.md", "content/m90/quiz.json"])
        self.assertEqual([f for f in files if any(w in f for w in ("qa", "exam", "hidden", "task", ".git"))], [])
    def test_agy_sees_nothing_outside_the_export(self):
        self.read(out=self.reply()); s = self.seen(); self.assertEqual(s["visible"], []); self.assertEqual(s["cwd"], "/module"); self.assertEqual(s["home"], [".gemini", ".local"]); self.assertNotIn("secret", json.dumps(s["env"]))
        self.assertLess(s["processes"], 5); self.assertEqual(set(s["top"]) - {"bin", "sbin", "lib", "lib64", "run"}, {"dev", "etc", "home" if str(self.home).startswith("/home") else self.home.parts[1], "module", "proc", "tmp", "usr"})
        self.assertEqual(list((self.work / "tmp").iterdir()), [], "the export stays behind")
    def test_a_link_to_a_hidden_task_is_refused(self):
        (self.course / "content/m90/link.md").symlink_to(self.work / "exam/m90/task.md"); self.commit(); self.refuses("leads out", out=self.reply()); self.assertFalse((self.gemini / "seen.json").exists())
    def test_without_the_wall_agy_does_not_start(self):
        write(self.gemini, {"scenario.json": "{}"}); no = 'echo 0 > /proc/sys/user/max_user_namespaces && exec "$@"'      # a system that forbids namespaces
        r = self.do("unshare", "--user", "--map-root-user", "sh", "-c", no, "no", sys.executable, SCRIPTS / "second_reader.py", "90", code=2); self.assertIn("cannot be closed off", r.stderr); self.assertFalse((self.gemini / "seen.json").exists())
    def test_the_first_module_has_none_before_it(self):
        write(self.course, {"content/m01/01.md": "# Start\n", "code/m01-start/a.cpp": ""}); self.commit(); write(self.gemini, {"scenario.json": json.dumps({"look": [], "out": self.reply()})})
        self.script("second_reader.py", "01"); self.assertEqual(self.seen()["files"], ["code/m01-start/a.cpp", "content/m01/01.md"]); self.script("second_reader.py", "77", code=1)

class Order(Home):
    """Which steps a module goes through, and what waits for what. The board is a stub."""
    ALL = ["write", "visuals", "exam", "blind", "luna", "haiku", "review", "fix", "bench", "merge"]
    def kind(self, kind): write(self.course, {"hermes/BACKLOG.json": json.dumps({"items": [{"module": "90", "kind": kind, "focus": "look at the gap"}]})}); self.commit()
    def dry(self): return {l.split()[0]: l.split(" after ")[1].split(" in ")[0].strip() for l in self.script("pipeline.py", "start", "90", "--dry-run").stdout.splitlines()}
    def test_a_rebuild_starts_with_the_writer_and_the_exam_waits_for_the_visuals(self):
        self.kind("rebuild"); d = self.dry(); self.assertEqual(list(d), self.ALL); self.assertEqual((d["write"], d["visuals"], d["exam"]), ("-", "write", "write, visuals")); self.assertEqual((d["blind"], d["review"], d["merge"]), ("exam", "blind, luna, haiku", "bench"))
        self.assertFalse((self.dir / "created.json").exists()); self.assertFalse((self.work / "m90").exists())
    def test_the_other_kinds_stay_as_they_were(self):
        self.kind("finish"); d = self.dry(); self.assertEqual(list(d), [s for s in self.ALL if s != "visuals"]); self.assertEqual(d["exam"], "write"); self.kind("audit"); d = self.dry(); self.assertEqual(list(d), self.ALL[2:]); self.assertEqual(d["exam"], "-")
        self.kind("film"); self.assertIn("no kind of work", self.script("pipeline.py", "start", "90", "--dry-run", code=1).stderr)
    def test_the_cards_on_the_board(self):
        self.kind("rebuild"); self.script("pipeline.py", "start", "90"); cards = dict(zip(self.ALL, json.loads((self.dir / "created.json").read_text())))
        def values(step, option): c = cards[step]; return [c[i + 1] for i, x in enumerate(c) if x == option]
        self.assertEqual(len(cards), 10); self.assertEqual(values("exam", "--parent"), ["t_1", "t_2"]); self.assertEqual((values("visuals", "--parent"), values("visuals", "--skill"), values("visuals", "--assignee")), (["t_1"], ["course-visuals"], ["course-writer"]))
        for step in ("write", "visuals", "fix"): self.assertNotIn("Hidden task", values(step, "--body")[0]); self.assertIn("look at the gap", values(step, "--body")[0])
        self.assertIn("merge 90 --no-push", values("merge", "--body")[0]); self.assertIn("cannot push", values("merge", "--body")[0])

class Students(Home):
    """What a student is told must not say which result we hope for: a student that wants to please could then miss on purpose, and the score would measure nothing."""
    HINT = re.compile(r"\bscor(e|es|ed|ing)\b|\bpoints\b|\b(good|bad|useful|welcome) result|\bis a result\b|\buseful\b|nothing to gain|\bhope\b|\bexpect(ed)?\b|\bwe (measure|test|want)|\btesting the course\b|\b\d+ of 12\b|\bor (less|more|better)\b|\bbaseline\b|\bcompare", re.I)
    def skill(self, name): return (SCRIPTS.parent / "student-skills" / name / "SKILL.md").read_text(encoding="utf-8")
    def test_no_skill_says_which_result_we_hope_for(self):
        names = sorted(p.parent.name for p in (SCRIPTS.parent / "student-skills").glob("*/SKILL.md")); self.assertEqual(names, ["course-blind", "course-student"])
        for name in names:
            with self.subTest(name): self.assertEqual([m.group() for m in self.HINT.finditer(self.skill(name))], [])
    def test_no_trial_card_says_it_either(self):
        self.script("pipeline.py", "start", "90"); cards = [c for c in json.loads((self.dir / "created.json").read_text()) if c[c.index("--assignee") + 1] in ("course-luna", "course-haiku")]; self.assertEqual(len(cards), 3)
        for c in cards:
            with self.subTest(c[0]): self.assertEqual([m.group() for m in self.HINT.finditer(c[0] + "\n" + c[c.index("--body") + 1])], [])
    def test_the_blind_student_is_asked_for_its_best_answers_and_its_reasons(self):
        text = self.skill("course-blind")
        for part in ("as well as you can from what you already know", "Answer every question", '"guess": false, "reason": "…"', "no answers, no reasons"): self.assertIn(part, text)

class Status(Home):
    def says(self, *cards, **runs):
        write(self.dir, {"board.json": json.dumps({"cards": [{"id": i, "title": f"m90 card {i}", "tenant": tenant, "status": status, "assignee": "course-checker", "started_at": started, "last_failure_error": None} for i, tenant, status, started in cards], "runs": runs})})
        return [l for l in self.script("pipeline.py", "status").stdout.splitlines() if l.startswith("WARNING")]
    def test_a_card_that_goes_in_circles_is_named(self):
        w = self.says(("t_a", "m90", "review", 1), ("t_b", "audit-program", "blocked", 1), ("t_c", "m90", "ready", 1), t_a=["review_requested", "changes_requested"] * 2, t_b=["crashed", "crashed", "crashed"], t_c=["rate_limited"] * 11)
        self.assertEqual(len(w), 3); self.assertIn("t_a", w[0]); self.assertIn("2 change requests", w[0]); self.assertIn("3 crashes", w[1]); self.assertIn("11 stops at a provider's limit", w[2])
    def test_once_is_not_a_circle_and_finished_cards_are_quiet(self):
        self.assertEqual(self.says(("t_a", "m90", "review", 1), ("t_b", "m90", "done", 1), ("t_c", "m90", "todo", None), t_a=["changes_requested", "crashed", "rate_limited", None], t_b=["crashed"] * 5), [])
    def test_a_board_that_does_not_answer_is_not_silence(self): self.assertIn("cannot be read: database is locked", self.says(("t_broken", "m90", "ready", 1))[0])

class Profiles(Home):
    MINE = {"model": {"provider": "old", "default": "old", "context_length": 5}, "platforms": {"signal": {"enabled": True}}, "terminal": {"backend": "local", "timeout": 1, "cwd": "/home/x/course", "ssh_sync_files": True}, "plugins": {"enabled": ["a"]},
            "telemetry": {"shared_metrics": {"enabled": False}}, "an_unknown_key": {"deep": ["ü", 1, None, "2026-12-26", "on"]}}
    def setUp(self):
        super().setUp(); self.hermes = self.home / ".hermes"; self.lead = self.hermes / "profiles/course-lead/config.yaml"
        write(self.hermes, {"skills/devops/sdlc-review/SKILL.md": "review\n", "profiles/course-lead/config.yaml": "# by hand\n" + yaml.safe_dump(self.MINE)}); self.lead.chmod(0o600); self.give_keys()
    def make(self, code=0, *names, **env): return self.script("make_profiles.py", *names, code=code, **{"HERMES_HOME": str(self.hermes), **env})
    def everything(self): return {str(p.relative_to(self.hermes)): p.read_bytes() for p in self.hermes.rglob("*") if p.is_file()}
    def test_only_its_own_keys_change(self):
        old = self.lead.read_bytes(); r = self.make(); new = yaml.safe_load(self.lead.read_text())
        for key in ("platforms", "plugins", "telemetry", "an_unknown_key"): self.assertEqual(new[key], self.MINE[key])
        self.assertEqual(new["terminal"], {"backend": "local", "timeout": 1800, "cwd": "/home/x/course"}); self.assertEqual(new["model"], {"provider": "anthropic", "default": "claude-opus-5-6", "context_length": 5})
        self.assertIn("model.default", r.stdout); self.assertEqual(self.lead.stat().st_mode & 0o777, 0o600); self.assertEqual([p.read_bytes() for p in (self.lead.parent / "backups/make_profiles").iterdir()], [old])
    def test_the_second_run_changes_nothing(self): self.make(); before = self.everything(); r = self.make(); self.assertEqual(self.everything(), before); self.assertEqual(r.stdout.count("nothing to change"), 6)
    def test_it_refuses_inside_a_profile(self):
        before = self.everything(); r = self.make(1, HERMES_HOME=str(self.lead.parent)); self.assertIn("HERMES_HOME is the folder of one profile", r.stderr); self.assertEqual(self.everything(), before)
    def test_a_file_that_cannot_be_read_stops_it_before_any_change(self):
        for text in ("a: [1\n", "- a list\n"): write(self.hermes, {"profiles/course-writer/config.yaml": text}); before = self.everything(); self.assertIn("No profile was changed", self.make(1).stderr); self.assertEqual(self.everything(), before)
    def test_both_reviewing_roles_get_the_skill(self):
        self.make(); self.assertEqual(sorted(p.parts[-5] for p in (self.hermes / "profiles").glob("*/skills/devops/sdlc-review/SKILL.md")), ["course-checker", "course-reviewer"])

    # Two students with the same key path cut each other's connection. The key here is an invented text: no real one is needed or looked at.
    KEY = "an invented key " + "x" * 20 + "\n"; WHO = ("course-haiku", "course-luna")
    def give_keys(self):
        self.ssh = self.home / ".ssh"; self.key = self.ssh / "coursebox"; write(self.ssh, {"coursebox": self.KEY}); self.key.chmod(0o600)
        for who in self.WHO: write(self.hermes, {f"profiles/{who}/.env": f"# by hand\nOTHER={who}\nTERMINAL_SSH_HOST=localhost\nTERMINAL_SSH_USER=student\nTERMINAL_SSH_KEY={self.key}\n"})
    def env_of(self, who): return (self.hermes / "profiles" / who / ".env").read_text().splitlines()
    def links(self): return {p.name: (os.readlink(p), p.lstat().st_ino, p.lstat().st_mtime_ns) for p in self.ssh.iterdir() if p.is_symlink()}
    def test_each_student_has_its_own_path_to_the_one_key(self):
        before = self.key.stat(); r = self.make(); paths = [self.ssh / f"coursebox-{who}" for who in self.WHO]
        for who, path in zip(self.WHO, paths):
            self.assertEqual(self.env_of(who), ["# by hand", f"OTHER={who}", "TERMINAL_SSH_HOST=localhost", "TERMINAL_SSH_USER=student", f"TERMINAL_SSH_KEY={path}"])
            self.assertTrue(path.is_symlink()); self.assertTrue(path.samefile(self.key)); self.assertIn(f"link {path}, .env", r.stdout); self.assertEqual((self.hermes / "profiles" / who / ".env").stat().st_mode & 0o777, 0o600)
        self.assertEqual(sorted(p.name for p in self.ssh.iterdir()), ["coursebox", *(p.name for p in paths), "id"]); after = self.key.stat()
        self.assertEqual((after.st_ino, after.st_mode, after.st_mtime_ns, self.key.read_text()), (before.st_ino, before.st_mode, before.st_mtime_ns, self.KEY))
    def test_the_key_is_neither_printed_nor_copied(self):
        r = self.make(); self.assertNotIn(self.KEY.strip(), r.all); self.assertEqual([n for n, data in self.everything().items() if self.KEY.strip().encode() in data], [])
    def test_no_other_profile_gets_a_path_and_the_main_one_stays(self):
        main = (self.hermes / ".env").read_bytes(); self.make(); self.assertEqual((self.hermes / ".env").read_bytes(), main)
        self.assertEqual(sorted(p.parent.name for p in (self.hermes / "profiles").glob("*/.env")), sorted(self.WHO)); self.assertFalse((self.hermes / "config.yaml").exists())
    def test_only_the_named_roles_change(self):
        before = self.everything(); r = self.make(0, *self.WHO); after = self.everything(); self.assertEqual(len(r.stdout.splitlines()), 2); self.assertEqual(len(self.links()), 2)
        self.assertEqual({n.split("/")[1] for n in after if after[n] != before.get(n)}, set(self.WHO)); self.assertEqual(set(before) - set(after), set())
    def test_an_unknown_role_stops_it_before_any_change(self):
        before = self.everything(); self.assertIn("no such role: luna", self.make(1, "course-haiku", "luna").stderr); self.assertEqual((self.everything(), self.links()), (before, {}))
    def test_the_second_run_leaves_the_links_alone(self): self.make(); before = self.links(); self.assertEqual(len(before), 2); self.assertEqual(self.make().stdout.count("nothing to change"), 6); self.assertEqual(self.links(), before)
    def test_something_else_in_the_place_of_a_link_stops_it_before_any_change(self):
        link = self.ssh / "coursebox-course-haiku"; before = self.everything()
        for put in (lambda: link.write_text("somebody's file\n"), lambda: link.symlink_to("id"), lambda: link.symlink_to("nowhere")):
            put(); there = (link.is_symlink(), link.lstat().st_ino); self.assertIn("is in the way", self.make(1).stderr)
            self.assertEqual(self.everything(), before); self.assertEqual((link.is_symlink(), link.lstat().st_ino), there); self.assertFalse((self.ssh / "coursebox-course-luna").is_symlink()); link.unlink()

class Preflight(Home):
    def lines(self, *args):
        write(self.course, {"hermes/preflight.sh": (SCRIPTS.parent / "preflight.sh").read_text()}); write(self.gemini, {"scenario.json": json.dumps({"signed_out": True})}); (self.course / "hermes/scripts").symlink_to(SCRIPTS)
        return self.do("bash", self.course / "hermes/preflight.sh", *args, code=1).stdout.splitlines()       # 1: the invented home has no gateway, no bench and no build
    def test_a_missing_skill_and_a_silent_model_are_seen(self):
        write(self.home, {".hermes/profiles/course-reviewer/skills/devops/sdlc-review/SKILL.md": "", ".hermes/profiles/course-lead/silent": ""}); l = self.lines()
        for line in ("ok    course-reviewer has the skill for reviews", "FAIL  course-checker has the skill for reviews", "ok    course-reviewer loads the skill for reviews and answers", "FAIL  course-checker loads the skill for reviews and answers",
                     "ok    course-writer gets an answer from its model", "FAIL  course-lead gets an answer from its model", "warn  the second reader (agy) is signed in"): self.assertIn(line, l)

if __name__ == "__main__": unittest.main(verbosity=2)
