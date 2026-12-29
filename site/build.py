#!/usr/bin/env python3
"""content/ + code/ -> site/dist: one page plus one JSON per module, fetched when opened."""
import html, json, re, shutil, sys, pathlib
from markdown_it import MarkdownIt
from pygments import highlight
from pygments.formatters import HtmlFormatter
from pygments.lexers import get_lexer_by_name, get_lexer_for_filename
import embed
root = pathlib.Path(__file__).resolve().parent.parent; here = root / "site"; dist = here / "dist"
shutil.rmtree(dist, ignore_errors=True); (dist / "modules").mkdir(parents=True)
(dist / '.nojekyll').touch()
if (here / 'assets').is_dir():
    shutil.copytree(here / 'assets', dist / 'assets')

def ready(nn):
    path = root / 'qa' / 'gates' / f'm{nn}.json'
    if not path.is_file():
        return False
    record = json.loads(path.read_text())
    return (record.get('module') == nn and record.get('gate') == 'ready'
            and record.get('passed') is True)

fmt = HtmlFormatter(nowrap=True)
def paint(code, lexer): return highlight(code, lexer, fmt)
ALIAS = {"cpp": "cpp", "c++": "cpp", "c": "c", "sh": "bash", "bash": "bash", "console": "console", "json": "json", "cmake": "cmake", "ini": "ini", "python": "python", "csharp": "csharp", "cs": "csharp", "http": "http", "diff": "diff", "systemd": "ini", "conf": "ini"}
def fence(self, tokens, i, options, env):
    t = tokens[i]; lang = (t.info.strip().split() or [""])[0].lower(); name = ALIAS.get(lang)
    if lang == "visual": env["visuals"] = env.get("visuals", 0) + 1; return embed.figure(embed.parse(t.content), env["folder"], md.render)
    body = paint(t.content, get_lexer_by_name(name)) if name else html.escape(t.content)
    cls = "code" if name and lang not in ("console",) else "plain"
    label = {"cpp": "C++", "bash": "Shell", "console": "Terminal"}.get(name, lang)
    bar = (f'<div class="tools">{html.escape(label)}<button class="copy" type="button">Copy</button></div>'
           if name else '')
    return f'<div class="{cls}">{bar}<pre tabindex="0"><code>{body}</code></pre></div>\n'
md = MarkdownIt("commonmark", {"html": True}).enable(["table", "strikethrough"]); md.add_render_rule("fence", fence)
KINDS = [("Key term", "term"), ("Pi 4B limit", "limit"), ("Common mistake", "mistake"), ("Coming from C#", "csharp"), ("On the bench", "bench"), ("Safety", "safety")]
def render(text, folder):
    env = {"folder": folder}; count = len(embed.blocks(text)); text = re.sub(r"\A\s*# .*\n", "", text); out = md.render(text, env)
    if env.get("visuals", 0) != count: raise embed.Wrong("a visual stands inside a list, a quote or another block, where the student pack does not find it. It needs lines of its own, without indent")
    for label, cls in KINDS: out = re.sub(r"<blockquote>\s*<p><strong>" + re.escape(label), f'<blockquote class="{cls}"><p><strong>' + label, out)
    out = out.replace("<table>", '<div class="scroll" tabindex="0"><table>').replace("</table>", "</table></div>")
    return re.sub(r'<a href="(?!https?:)[^"]*">(.*?)</a>', r"\1", out)   # links between source files mean nothing here
def title(text): return re.search(r"^# (.+)$", text, re.M).group(1).strip()
mods, words = [], 0
for c in sorted((root / "content").glob("m*")):
    if not (c / "quiz.json").exists(): continue
    meta = json.load(open(c / "meta.json")); nn = meta["number"]; code = next((root / "code").glob(f"m{nn}-*")); steps = []
    def step(kind, f, minutes):
        global words
        t = (c / f).read_text(); words += len(re.sub(r"```.*?```", "", t, flags=re.S).split())
        try: body = render(t, c)
        except embed.Wrong as e: sys.exit(f"content/{c.name}/{f}: {e}")
        steps.append({"kind": kind, "title": title(t).replace("`", ""), "minutes": minutes, "html": body})
    for l in meta["lessons"]: step("Lesson", l["file"], l["minutes"])
    step("Tutorial", "tutorial.md", meta["tutorial"]["minutes"]); step("Lab", "lab.md", meta["lab"]["minutes"]); step("Walkthrough", "lab-review.md", meta["review"]["minutes"])
    quiz = json.load(open(c / "quiz.json")); quiz = quiz["questions"] if isinstance(quiz, dict) else quiz
    inline = lambda s: md.renderInline(s) if "```" not in s else md.render(s)
    quiz = [{"id": q["id"], "q": inline(q["q"]), "options": [inline(str(o)) for o in q["options"]], "answer": q["answer"], "explain": inline(q["explain"])} for q in quiz]
    files = []
    for p in sorted(code.rglob("*")):
        rel = p.relative_to(code)
        if p.is_file() and not set(rel.parts) & {"build", "__pycache__"} and p.suffix in (".cpp", ".hpp", ".h", ".py", ".sh", ".txt", ".md", ".service", ".conf", ".json", ".ini"):
            t = p.read_text()
            try: lx = get_lexer_for_filename(p.name)
            except Exception: lx = get_lexer_by_name("text")
            files.append({"path": str(rel), "html": paint(t, lx)})
    json.dump({"steps": steps, "quiz": quiz, "files": files, "dir": code.name}, open(dist / f"modules/m{nn}.json", "w"), ensure_ascii=False)
    mods.append({k: meta[k] for k in ("number", "slug", "title", "part", "hours", "summary", "outcomes", "builds")} |
                {"ready": ready(nn), "questions": len(quiz),
                 "steps": [[s["kind"], s["title"], s["minutes"]] for s in steps]})
qa = json.load(open(root / "qa/summary.json")) if (root / "qa/summary.json").exists() else {}
page = (here / "template.html").read_text().replace("/*VISUAL_CSS*/", embed.CSS).replace("/*VISUAL_SCRIPT*/", embed.SCRIPT)
page = page.replace("/*DATA*/", "const MODS=" + json.dumps(mods, ensure_ascii=False).replace("</", "<\\/") + ";const QA=" + json.dumps(qa) + ";").replace("<!--CIRCUIT-->", (here / "circuit.svg").read_text())
page = page.replace("{{HOURS}}", str(round(sum(m["hours"] for m in mods)))).replace("{{MODS}}", str(len(mods))).replace("{{LESSONS}}", str(sum(1 for m in mods for s in m["steps"] if s[0] == "Lesson")))
(dist / "index.html").write_text(page)
print(len(mods), "modules", words, "words", sum(m["hours"] for m in mods), "hours;", sum(f.stat().st_size for f in dist.rglob("*") if f.is_file()) // 1024, "KB")
