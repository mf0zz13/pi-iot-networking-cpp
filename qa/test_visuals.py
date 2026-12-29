#!/usr/bin/env python3
"""Do the visuals do what AUTHORING.md promises, from the lesson to the student's room?
  python3 qa/test_visuals.py             all tests, some minutes on the studio Pi
  python3 qa/test_visuals.py Site        one class: Site, Pack, Gemini or Browser
Everything happens in an invented course in a new folder. agy and hermes are the small programs of test_pipeline.py, so no model is asked and no board is touched.
Browser opens invented visuals in the real browser from $COURSE_WORK/visuals-venv. Without it that class is skipped, and then nobody has tested what check finds.
How the gate treats visuals is tested in test_release_gates.py, class Visuals."""
import json, os, pathlib, re, shutil, sys, unittest
import test_pipeline
from test_pipeline import REPO, SCRIPTS, write
VENV = pathlib.Path(os.environ.get("COURSE_BROWSER") or pathlib.Path(os.environ.get("COURSE_WORK", pathlib.Path.home() / "course-work")) / "visuals-venv")
BLOCK = "```visual\nfile: {}\ncaption: The \"second\" one overtakes\ntext: Datagram 2 arrives before datagram 1.\n  The receiver: notices it by the number.\n```\n"
SVG = '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 360 200"><rect width="360" height="200" fill="#182032"/><text x="20" y="100" font-size="20" fill="#fff">GPIO17 {}</text></svg>\n'
KINDS = ("concept", "applied", "course")
META = {"number": "90", "slug": "demo", "title": "Demo", "part": "Part 9", "hours": 1, "summary": "", "outcomes": [], "builds": [], "introduces": ["x"], "lessons": [{"file": "01.md", "minutes": 20}],
        "tutorial": {"minutes": 10}, "lab": {"minutes": 20}, "review": {"minutes": 10}}
MODULE = {"content/m90/01.md": "# Idea\n\nBefore.\n\n" + BLOCK.format("still.svg") + "\nAfter.\n", "content/m90/visuals/still.svg": SVG.format("red"), "content/m90/tutorial.md": "# T\n", "content/m90/lab.md": "# L\n", "content/m90/lab-review.md": "# R\n",
          "content/m90/meta.json": json.dumps(META), "content/m90/quiz.json": json.dumps([{"id": i + 1, "kind": KINDS[i % 3], "q": "q", "options": ["a", "b"], "answer": 0, "explain": "e"} for i in range(12)]),
          "CONTRACT.md": "", "SYLLABUS.md": "", "code/check.sh": "", "code/cmake/x": "", "code/testing/x": "", "code/tools/x": "", "qa/STUDENT.md": "How to work.\n"}

class Module(test_pipeline.Home):
    def setUp(self):
        super().setUp(); shutil.rmtree(self.course / "content"); write(self.course, MODULE)
        for f in ("site/build.py", "site/embed.py", "site/template.html", "site/circuit.svg", "qa/make_pack.py"): (self.course / f).parent.mkdir(exist_ok=True); shutil.copy(REPO / f, self.course / f)
        self.lesson = self.course / "content/m90/01.md"; self.commit()
    def visual(self, name, source, **env): write(self.course, {f"content/m90/visuals/{name}": source})
    def place(self, *names): self.lesson.write_text("# Idea\n\n" + "\n".join(BLOCK.format(n) for n in names))

class Site(Module):
    """build.py puts a visual into a closed frame, and stops if something is missing."""
    def build(self, code=0): return self.do(sys.executable, self.course / "site/build.py", code=code)
    def page(self): return json.loads((self.course / "site/dist/modules/m90.json").read_text())["steps"][0]["html"]
    def stops(self, *words): r = self.build(1); [self.assertIn(w, r.stderr) for w in ("content/m90/01.md", *words)]; self.assertNotIn("Traceback", r.stderr)
    def test_a_visual_stands_in_a_closed_frame(self):
        self.build(); h = self.page(); self.assertEqual(re.findall(r'<iframe sandbox="([^"]*)"', h), ["allow-scripts"]); self.assertIn("default-src &#x27;none&#x27;", h); self.assertNotIn("<svg", h); self.assertIn("&lt;svg", h)
        self.assertIn("<figcaption>The &quot;second&quot; one overtakes</figcaption>", h); self.assertIn("The receiver: notices it by the number.", h); self.assertNotIn("still.svg", h)
        index = (self.course / "site/dist/index.html").read_text(); self.assertIn("frame-src 'none'", index); self.assertNotIn("/*VISUAL", index)
    def test_the_policy_comes_before_everything_in_the_file(self):
        self.visual("play.html", "<script>early()</script><!doctype html><html><head><title>x</title></head><body></body></html>"); self.place("play.html"); self.build(); h = self.page(); self.assertLess(h.index("Content-Security-Policy"), h.index("early()"))
    def test_a_missing_file_stops_the_build(self): (self.course / "content/m90/visuals/still.svg").unlink(); self.stops("missing: m90/visuals/still.svg")
    def test_a_missing_description_or_caption_stops_the_build(self):
        t = self.lesson.read_text(); self.lesson.write_text(re.sub(r"text: .*\n.*\n", "", t)); self.stops("still.svg lacks a description in words"); self.lesson.write_text(re.sub(r"text: .*\n.*\n", "text:   \n", t)); self.stops("lacks a description")
        self.lesson.write_text(re.sub(r"caption: .*\n", "", t)); self.stops("lacks a caption"); self.lesson.write_text(t.replace("file: still.svg", "file: ../still.svg")); self.stops("is no name"); self.lesson.write_text(t.replace("caption:", "title: x\ncaption:")); self.stops("no field 'title'")
    def test_a_block_that_the_student_pack_would_miss_stops_the_build(self): self.lesson.write_text("# Idea\n\n> " + BLOCK.format("still.svg").replace("\n", "\n> ")); self.stops("needs lines of its own")
    def test_an_address_to_load_stops_the_build(self):
        for source in ("<img src='https://example.com/a.png'>", "<link rel=stylesheet href=a.css>", "<style>@import 'a.css'</style>", "<style>p{background:url(//example.com/a)}</style>", "<a href=\"https://example.com\">x</a>", "<iframe></iframe>", "<script>new RTCPeerConnection()</script>"):
            with self.subTest(source): self.visual("play.html", source); self.place("play.html"); self.stops("play.html: contains")
        for source in ("<p>Open http://bench.local:8080</p>", "<img src='data:image/png;base64,AA'>", "<script>const data = [1], u = new URL('x:y'); for (let i = 0; i<base; i++) img.src = u</script>", "<svg><use href=\"#a\"/><path fill='url(#g)'/></svg>"):
            with self.subTest(source): self.visual("play.html", source); self.build()
    def test_a_still_picture_has_no_script(self): self.visual("still.svg", "<svg><script>1</script></svg>"); self.stops("without scripts"); self.visual("still.svg", "<p>x</p>"); self.stops("one <svg>")

class Pack(Module):
    """The student's room gets the words, not the picture."""
    def pack(self, code=0):
        r = self.do(sys.executable, self.course / "qa/make_pack.py", "90", self.work / "out/pack", code=code); out = self.work / "out/pack"
        return r if code else {str(p.relative_to(out)): p.read_text() for p in out.rglob("*") if p.is_file()}
    def test_the_student_gets_the_description(self):
        p = self.pack(); t = p["read/01.md"]; self.assertIn("The \"second\" one overtakes", t); self.assertIn("Datagram 2 arrives before datagram 1.\nThe receiver: notices it by the number.", t); self.assertIn("Before.", t); self.assertIn("After.", t)
        for word in ("```", "still.svg", "file:"): self.assertNotIn(word, t)
        self.assertFalse([n for n in p if "visuals" in n or n.endswith((".svg", ".html"))]); self.assertNotIn("GPIO17", "".join(p.values()))
    def test_a_lesson_without_a_visual_is_copied_as_it_is(self):
        t = "# Idea\r\n\n```text\nvisual\n```\nvisual words\n"; self.lesson.write_bytes(t.encode()); self.pack(); self.assertEqual((self.work / "out/pack/read/01.md").read_bytes(), t.encode())
    def test_only_a_change_of_the_words_changes_the_pack(self):
        a = self.pack(); self.visual("still.svg", SVG.format("green")); self.assertEqual(self.pack(), a); self.lesson.write_text(self.lesson.read_text().replace("arrives before", "overtakes")); self.assertNotEqual(self.pack(), a)
    def test_a_block_without_words_stops_the_pack(self): self.lesson.write_text(re.sub(r"text: .*\n.*\n", "", self.lesson.read_text())); self.assertIn("lacks a description", self.pack(1).stderr)

class Gemini(Module):
    """plan, draft and look, with an invented agy behind the real wall."""
    def ask(self, *args, code=0, answer=None, **scenario):
        write(self.gemini, {"scenario.json": json.dumps({"look": [str(p) for p in (self.course, self.work, self.home / ".ssh")], "out": json.dumps({"status": "SUCCESS", "structured_output": answer}), **scenario})}); return self.script("visuals.py", *args, code=code)
    def seen(self): return json.loads((self.gemini / "seen.json").read_text())
    def prompt(self): a = self.seen()["argv"]; return a[a.index("--print") + 1]
    PROPOSAL = {"lesson": "01.md", "after": "Before.", "name": "overtaken", "idea": "i", "kind": "interactive", "does": "d", "notice": "n", "why": "w"}
    def test_plan(self):
        out = self.work / "visuals/m90/plan.json"; self.ask("plan", "90", answer={"proposals": [self.PROPOSAL]}); d = json.loads(out.read_text()); self.assertEqual((d["model"], d["proposals"]), ("gemini-helium-xhigh", [self.PROPOSAL]))
        s = self.seen(); self.assertEqual(s["visible"], []); self.assertIn("--sandbox", s["argv"])
        for wrong in ({}, {"proposals": [{**self.PROPOSAL, "lesson": "07.md"}]}, {"proposals": [{**self.PROPOSAL, "kind": "film"}]}, {"proposals": [{"lesson": "01.md"}]}): self.assertIn("no answer, bad JSON", self.ask("plan", "90", code=2, answer=wrong).stderr); self.assertFalse(out.exists(), "an old plan would pass for a new one")
    def test_no_answer_says_why(self):
        for words, scenario in (("limit reached", {"exit": 1, "out": json.dumps({"status": "ERROR", "error": "Model quota reached"})}), ("not signed in", {"signed_out": True})): r = self.ask("plan", "90", code=2, **scenario); self.assertIn(f"visuals: no answer, {words}", r.stderr); self.assertIn("Go on without Gemini", r.stderr)
    def test_draft_goes_to_the_desk_and_never_into_content(self):
        answer = {"source": "```html\n<!doctype html><p>2 before 1</p>\n```", "caption": "c", "text": "t", "unsure": ["the port"]}; desk = self.work / "visuals/m90"; self.assertIn("no brief", self.ask("draft", "90", "play.html", code=1, answer=answer).stderr); self.assertFalse((self.gemini / "seen.json").exists())
        write(desk, {"play.html.brief.md": "Show number 4711."}); r = self.ask("draft", "90", "play.html", answer=answer); self.assertEqual((desk / "play.html").read_text(), "<!doctype html><p>2 before 1</p>\n"); self.assertIn("unsure: the port", r.stdout); self.assertEqual(self.do("git", "status", "--porcelain").stdout, "")
        p = self.prompt(); self.assertIn("4711", p); self.assertIn('data-control="play"', p); self.assertIn("GPIO17", p); self.ask("draft", "90", "../play.html", code=1, answer=answer)
    def test_look_gets_pictures_and_lessons_and_not_the_code(self):
        self.assertIn("check 90 first", self.ask("look", "90", code=1).stderr); shots = self.work / "visuals/m90/shots"; picture = "still.svg/360-light-00-start.png"; sha = __import__("hashlib").sha256((self.course / "content/m90/visuals/still.svg").read_bytes()).hexdigest()
        write(shots, {picture: "png", "check.json": json.dumps({"still.svg": {"sha256": sha, "problems": [], "notes": [], "shots": ["360-light-00-start.png", "360-dark-00-start.png"]}}), "still.svg/360-dark-00-start.png": "png"}); problem = {"file": picture, "kind": "contradicts", "claim": "wrong pin", "evidence": "top"}
        r = self.ask("look", "90", answer={"pictures": [{"file": f"pictures/{picture}", "shows": "s"}], "problems": [{**problem, "quote": "Datagram 2 arrives", "lesson": "01.md"}, {**problem, "quote": "not there"}]}); s = self.seen()
        self.assertEqual(s["files"], ["content/m90/01.md", "content/m90/lab-review.md", "content/m90/lab.md", "content/m90/tutorial.md", "pictures/still.svg/360-dark-00-start.png", f"pictures/{picture}"]); self.assertEqual(s["visible"], [])
        self.assertIn("[contradicts]", r.stdout); self.assertIn("QUOTE NOT FOUND", r.stdout); self.assertIn("no word about 1 of 2 pictures", r.stdout); self.assertIn("They are claims", r.stdout)
        self.visual("still.svg", SVG.format("green")); self.assertIn("as they are now", self.ask("look", "90", code=1).stderr); self.assertFalse((self.work / "visuals/m90/look.json").exists())
    def test_made_notes_who_made_it(self):
        self.ask("made", "90", "none.svg", "x", code=1); self.ask("made", "90", "still.svg", "", code=1); self.ask("made", "90", "still.svg", "claude-opus-5-6 drew it"); self.assertEqual(json.loads((self.course / "qa/visuals/m90.json").read_text())["made"], {"still.svg": "claude-opus-5-6 drew it"})

HEAD = "<!doctype html><html lang='en'><head><title>t</title><style>body{font:16px system-ui;background:light-dark(#fff,#0f1420);color:light-dark(#111,#eee)}button{min-height:44px}</style></head><body>"
BUTTONS = "".join(f"<button data-control='{n}'>{n}</button>" for n in ("play", "pause", "step", "reset"))
# Five events; go(n) shows the state after n of them
RUN = HEAD + "<svg viewBox='0 0 300 100'><rect id='r' width='30' height='30' fill='#c22'/></svg><p aria-live='polite' id='t'></p>" + BUTTONS + """<script>
let n = 0, timer; const $ = c => document.querySelector(`[data-control=${c}]`), go = i => { n = i; r.setAttribute('x', n * 40); t.textContent = `Simulation: event ${n} of 5` }, stop = () => clearInterval(timer);
$('step').onclick = () => { stop(); if (n < 5) go(n + 1) }; $('reset').onclick = () => { stop(); go(0) }; $('pause').onclick = stop; $('play').onclick = () => { stop(); timer = setInterval(() => n < 5 ? go(n + 1) : stop(), 400) }; go(0)</script></body></html>"""
# The same five events, but each one takes 1.6 seconds to arrive, and only then the text says so. Another press completes the movement first, and Step goes off at the end of the fifth
SLOW = RUN.split("<script>")[0] + """<script>
let n = 0, timer, way; const $ = c => document.querySelector(`[data-control=${c}]`), show = () => { r.setAttribute('x', n * 40); t.textContent = `Simulation: event ${n} of 5`; $('step').disabled = n === 5 };
const land = () => { if (way) { way.onfinish = null; way.cancel(); way = null; n++; show() } }, go = () => { land(); if (n === 5) return; if (matchMedia('(prefers-reduced-motion: reduce)').matches) { n++; show() } else { way = r.animate([{transform: 'none'}, {transform: 'translateX(40px)'}], 1600); way.onfinish = land } }, stop = () => clearInterval(timer);
$('step').onclick = () => { stop(); go() }; $('reset').onclick = () => { stop(); land(); n = 0; show() }; $('pause').onclick = () => { stop(); land() }; $('play').onclick = () => { stop(); go(); timer = setInterval(go, 2500) }; show()</script></body></html>"""
PICTURE = "<svg viewBox='0 0 300 100'><rect id='r' width='30' height='30' fill='#c22'/></svg>"; MOVE = "<button onclick=\"r.setAttribute('x', 90)\">move</button>"
GOOD = {"still.svg": SVG.format("red"), "run.html": RUN, "slow.html": SLOW, "noise.html": RUN.replace("stop(); go(0) }", "stop(); go(0); r.setAttribute('fill', '#cc2223') }"),      # nobody can see one level of blue
         "slider.html": HEAD + PICTURE + "<label>x <input type='range' max='200' value='0' oninput=\"r.setAttribute('x', value)\"></label></body>"}
BAD = {   # name: (source, what check must say, at least in this view)
    "net-fetch.html": (HEAD + PICTURE + MOVE + "<script>fetch('https://example.com/a').catch(() => {})</script>", "asks for the network", "360-light"),
    "net-goes.html": (HEAD + PICTURE + MOVE + "<script>location.href = 'https://example.com/b'</script>", "asks for the network", "360-light"),
    "error.html": (HEAD + PICTURE + "<button onclick='nothing()'>x</button>" + MOVE, "script error", "1100-dark"),
    "wide.html": (HEAD + PICTURE + MOVE + "<div style='width:500px'>wide</div>", "scrolls sideways", "360-light"),
    "later-wide.html": (HEAD + PICTURE + "<button onclick=\"r.setAttribute('x', 90); w.style.width = '500px'\">x</button><div id='w'>w</div>", "scrolls sideways or is cut off after 'x'", "360-light"),
    "empty.html": (HEAD + "<canvas width='300' height='150'></canvas>" + MOVE.replace("r.set", "this.set"), "the picture is empty", "360-light"),
    "starts.html": (RUN.replace("go(0)</script>", "go(0); $('play').click()</script>"), "moves by itself", "1100-light"),
    "no-pause.html": (RUN.replace("$('pause').onclick = stop;", ""), "goes on after pause", "360-light"),
    "no-reset.html": (RUN.replace("stop(); go(0) }", "stop() }"), "reset does not bring back", "1100-light"),
    "no-step.html": (RUN.replace("<button data-control='step'>step</button>", "").replace("$('step').onclick", "window.x"), "needs a control for step", "360-light"),
    "covered.html": (HEAD + PICTURE + MOVE + "<div style='position:fixed;inset:0'></div>", "a control that something covers", "360-light"),
    "dead.html": (HEAD + PICTURE + "<button>x</button>", "no control changes the picture", "360-dark"),
}
def browser_starts():
    env = {**os.environ, "COURSE_BROWSER": str(VENV)}; return __import__("subprocess").run([sys.executable, SCRIPTS / "visuals.py", "browser"], capture_output=True, env=env).returncode == 0

@unittest.skipUnless(browser_starts(), "NOT TESTED IN A BROWSER: visuals.py browser does not start one")
class Browser(Module):
    def setUp(self): super().setUp(); self.env["COURSE_BROWSER"] = str(VENV); shutil.rmtree(self.course / "content/m90/visuals")
    def check(self, sources, code):
        for n, s in sources.items(): self.visual(n, s)
        self.place(*sources); r = self.do(sys.executable, SCRIPTS / "visuals.py", "check", "90", code=code, seconds=1500); return r, json.loads((self.course / "qa/visuals/m90.json").read_text())
    def test_good_visuals_pass_and_leave_screenshots_outside_git(self):
        r, d = self.check(GOOD, 0); self.assertTrue(d["passed"]); self.assertEqual({n: c["problems"] for n, c in d["checked"].items()}, {n: [] for n in GOOD}); shots = sorted(p.name for p in (self.work / "visuals/m90/shots/run.html").iterdir())
        for view in ("360-light", "360-dark", "1100-light", "1100-dark"): self.assertIn(f"{view}-00-start.png", shots)
        for name in ("run.html", "slow.html"): self.assertEqual(len(list((self.work / f"visuals/m90/shots/{name}").glob("360-light-*step.png"))), 5, f"{name}: one picture for each event, taken when it has ended")
        self.assertEqual(self.do("git", "status", "--porcelain", "-uall").stdout.split("\n")[-2], "?? qa/visuals/m90.json")
    def test_each_fault_is_found(self):
        r, d = self.check({n: s for n, (s, _, _) in BAD.items()}, 1); self.assertFalse(d["passed"])
        for name, (_, what, view) in BAD.items():
            with self.subTest(name): said = d["checked"][name]["problems"]; self.assertTrue([p for p in said if p.startswith(view) and what in p], said)
        self.assertFalse([p for p in d["checked"]["wide.html"]["problems"] if p.startswith("1100")])
    def test_on_the_site_the_frame_has_its_height_before_the_reader_is_there(self):
        """On the real page, because the page that check makes has the visual at the top, where the browser draws it at once."""
        self.visual("tall.html", HEAD + "<div style='height:700px'>tall</div><button>x</button>"); self.lesson.write_text("# Idea\n\n" + "Words.\n\n" * 200 + BLOCK.format("tall.html")); self.do(sys.executable, self.course / "site/build.py")
        write(self.dir, {"open.py": f"""import functools, http.server, threading
from playwright.sync_api import sync_playwright
class Quiet(http.server.SimpleHTTPRequestHandler):
    def log_message(self, *a): pass
server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(Quiet, directory={str(self.course / "site/dist")!r})); threading.Thread(target=server.serve_forever, daemon=True).start()
with sync_playwright() as p:
    b = p.chromium.launch(args=["--host-resolver-rules=MAP * ~NOTFOUND, EXCLUDE 127.0.0.1"]); g = b.new_page(viewport={{"width": 360, "height": 800}}); g.goto(f"http://127.0.0.1:{{server.server_port}}/index.html#m90-1"); g.locator(".visual iframe").wait_for(); g.wait_for_timeout(1500)
    box = g.locator(".visual iframe").bounding_box(); print(box["y"] > 1600, 700 < box["height"] < 900, g.evaluate("document.documentElement.scrollWidth"), g.evaluate("scrollY")); b.close()
"""}); self.assertEqual(self.do(VENV / "bin/python", self.dir / "open.py", PLAYWRIGHT_BROWSERS_PATH=str(VENV / "browsers")).stdout.split(), ["True", "True", "360", "0"])
    def test_a_script_without_an_end_is_stopped(self):
        write(self.dir, {"short.py": f"import sys; sys.path.insert(0, {str(SCRIPTS)!r}); import visuals; real = visuals.in_browser; visuals.in_browser = lambda *a: real(*a, seconds=int(sys.argv[1])); visuals.check('90', False)"}); self.visual("loop.html", HEAD + PICTURE + "<script>for (;;);</script>"); self.place("loop.html")
        for seconds, words in ((90, "does not answer: a script that never ends"), (3, "did not come to an end")):      # seen from inside, and cut off from outside
            with self.subTest(words): self.assertIn(words, self.do(sys.executable, self.dir / "short.py", seconds, code=1).stdout)

if __name__ == "__main__": unittest.main(verbosity=2)
