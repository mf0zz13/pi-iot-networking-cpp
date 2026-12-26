"""A visual in a lesson: the block that places it, the closed frame it runs in, and the words that stand for it.
Used by site/build.py, qa/make_pack.py, hermes/scripts/visuals.py and gate.py, so that all of them mean the same thing. Standard library only.

A lesson says:
    ```visual
    file: overtaken.html
    caption: One line, shown under the picture.
    text: What the picture shows and what follows from it, in words.
      It may go on over several lines, until the block ends.
    ```
The file lies in content/mNN/visuals/: .html if the student does something with it, .svg if it is still."""
import html, pathlib, re

# Nothing may be loaded and nothing may be sent. The page around it adds frame-src 'none' (template.html), so the frame cannot go to another address either
POLICY = "default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; img-src data:; form-action 'none'; base-uri 'none'"
KEYS = ("file", "caption", "text")
FENCE = re.compile(r"^ {0,3}(`{3,}|~{3,})[ \t]*visual\b[^\n]*\n(.*?)^ {0,3}\1[`~]*[ \t]*$", re.M | re.S | re.I)

class Wrong(ValueError):
    """The block or the file cannot be used. The message is for the writer."""

def parse(block):
    """{file, caption, text} of the lines inside the fence."""
    out, key = {}, None
    for line in block.splitlines():
        m = re.match(r"(\w+):[ \t]*(.*)", line) if key != "text" else None      # after "text:" everything is text, also a line with a colon
        if m and m[1] not in KEYS: raise Wrong(f"a visual has no field '{m[1]}', only {', '.join(KEYS)}")
        if m and m[1] in out: raise Wrong(f"a visual has '{m[1]}:' twice")
        if m: key = m[1]; out[key] = m[2]
        elif key == "text": out[key] += "\n" + line.strip()
        elif line.strip(): raise Wrong(f"a visual starts with 'file:', and only the text may go on over several lines: '{line.strip()[:60]}'")
    out = {k: v.strip() for k, v in out.items()}; name = out.get("file", "")
    for k, what in (("file", "the name of its file"), ("caption", "a caption"), ("text", "a description in words")):
        if not out.get(k): raise Wrong(f"the visual {name or '(no name)'} lacks {what} ('{k}:')")
    if not re.fullmatch(r"[a-z0-9][a-z0-9-]*\.(html|svg)", name): raise Wrong(f"'{name}' is no name for a visual: small letters, digits and '-', then .html or .svg, without a folder")
    return out

def blocks(markdown): return [parse(m[2]) for m in FENCE.finditer(markdown)]

def in_words(markdown):
    """The lesson for a reader who gets no pictures. The file's name stays out, so renaming or changing a picture changes nothing here."""
    def words(m): v = parse(m[2]); return f"**Picture, described in words: {v['caption']}**\n\n{v['text']}\n"
    return FENCE.sub(words, markdown)

# What the policy would block anyway, found without a browser and with a clear message. Only what loads: a visual may show an address as text.
ASKS = ((r"(?<![\w)\]])<(link|iframe|frame|object|embed|base|portal)\b", "the tag <{}>"), (r"<meta[^>]*http-equiv", "a <meta http-equiv>"), (r"@import", "@import"), (r"\bRTCPeerConnection\b", "RTCPeerConnection"),
        (r"<[a-z][^<>]*[\s\"'](?:src|srcset|href|xlink:href|poster|action|formaction|data)\s*=\s*[\"']?\s*(?![\"'#]|data:)([^\s\"'>]+)", "an address to load: {}"), (r":[^;{}<>]*\burl\(\s*[\"']?(?![\"'#]|data:)([^\s\"')]+)", "an address to load: {}"))
def problems_in(name, source):
    """What is wrong with a file, as far as reading it can tell. visuals.py check tells the rest."""
    bad = [f"{name}: contains {what.format(*(g[:60] for g in m.groups()))}. A visual holds everything itself" for pattern, what in ASKS if (m := re.search(pattern, source if name.endswith(".html") else re.sub(r"<\?xml.*?\?>|<!DOCTYPE[^>]*>", "", source, flags=re.S), re.I))]
    if not source.strip(): bad.append(f"{name}: is empty")
    elif name.endswith(".svg") and (not re.search(r"<svg\b", source) or re.search(r"<script\b|\son\w+\s*=", source, re.I)): bad.append(f"{name}: a still picture is one <svg> without scripts. With scripts it is an .html")
    return bad

def read(folder, name):
    path = pathlib.Path(folder) / "visuals" / name
    if not path.is_file(): raise Wrong(f"missing: {path.parent.parent.name}/visuals/{name}")
    source = path.read_text(encoding="utf-8"); bad = problems_in(name, source)
    if bad: raise Wrong("; ".join(bad))
    return source

# Goes in front of the file. The parser puts all of it into the head, before the first line of the visual, so the policy holds from the start.
# The frame has no origin of its own, so the page cannot look inside to see how high it is: it has to say so itself.
# It says so once on load as well: the browser draws nothing below the visible part of the page, and an observer alone would wait until the reader is there.
FRONT = f"""<!doctype html><meta charset="utf-8"><meta http-equiv="Content-Security-Policy" content="{POLICY}"><meta name="viewport" content="width=device-width,initial-scale=1">
<style>:root{{color-scheme:light dark}}:root[data-theme=light]{{color-scheme:light}}:root[data-theme=dark]{{color-scheme:dark}}body{{margin:0}}body>svg{{display:block;width:100%;height:auto}}</style>
<script>addEventListener('message',e=>{{if(e.source===parent&&/^(light|dark)$/.test(e.data?.theme))document.documentElement.dataset.theme=e.data.theme}});
{{const say=()=>parent.postMessage({{visualHeight:document.documentElement.getBoundingClientRect().height}},'*');addEventListener('load',say);addEventListener('DOMContentLoaded',()=>new ResizeObserver(say).observe(document.documentElement))}}</script>
"""
def document(source): return FRONT + re.sub(r"^\s*<\?xml.*?\?>", "", source, flags=re.S)
def frame(source, caption): return f'<iframe sandbox="allow-scripts" title="{html.escape(caption)}" srcdoc="{html.escape(document(source))}"></iframe>'
def figure(visual, folder, render):
    """render: how the page turns the description into HTML."""
    return (f'<figure class="visual">{frame(read(folder, visual["file"]), visual["caption"])}<figcaption>{html.escape(visual["caption"])}</figcaption>'
            f'<details><summary>The same in words</summary>{render(visual["text"])}</details></figure>\n')

# For the page around the frames: site/template.html, and the page that visuals.py check makes
CSS = ".visual{margin:24px 0}.visual iframe{display:block;width:100%;height:320px;border:1px solid var(--line);border-radius:8px}.visual figcaption{color:var(--soft);font-size:15.5px;margin:8px 0}"
SCRIPT = """addEventListener('message',e=>{const f=[...document.querySelectorAll('.visual iframe')].find(f=>f.contentWindow===e.source),h=e.data?.visualHeight,t=document.documentElement.dataset.theme;if(!f||!(h>0&&h<5000))return;f.style.height=Math.ceil(h)+2+'px';if(t)f.contentWindow.postMessage({theme:t},'*')});"""

def used(folder):
    """{file: [(lesson, visual)]} for the module folder content/mNN."""
    out = {}
    for f in sorted(pathlib.Path(folder).glob("*.md")):
        try: found = blocks(f.read_text(encoding="utf-8"))
        except Wrong as e: raise Wrong(f"{f.name}: {e}") from None
        for v in found: out.setdefault(v["file"], []).append((f.name, v))
    return out

def files(folder): return sorted(p for p in (pathlib.Path(folder) / "visuals").rglob("*") if p.is_file())

def problems(folder):
    """Everything that would stop the build or leave something behind."""
    try: placed = used(folder)
    except Wrong as e: return [str(e)]
    bad = []
    for name in placed:
        try: read(folder, name)
        except (Wrong, UnicodeDecodeError) as e: bad.append(f"{placed[name][0][0]}: {e}")
    return bad + [f"visuals/{p.relative_to(pathlib.Path(folder) / 'visuals')} stands in no lesson" for p in files(folder) if str(p.relative_to(pathlib.Path(folder) / "visuals")) not in placed]
