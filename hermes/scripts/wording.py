"""Does a text say that the hardware was checked? gate.py and pipeline.py ask before anything is sent. Whether it is true stands in the records: `wired.py claim`.
This is a list of wordings: it catches the usual ones, and there will always be others. So no hit does not mean that a text is true.
  1. reading()   the text as a reader sees it. A line end inside a paragraph is a space, so wrapping a sentence never changes the answer
  2. clauses()   where one statement ends and the next begins
  3. CLAIM, SAID the wordings
  4. excused()   a "not", a plan or a count excuses a claim only if it belongs to that claim: "no open findings" says nothing about the hardware"""
import bisect, html, re
from common import ROOT
PUBLIC = ("README.md", "STATUS.md", "qa/RESULTS.md", "qa/summary.json", "qa/summarize.py", "site/template.html")
def words(*parts): return "(?:" + "|".join(" ".join(parts).split()) + ")"

# --- 1. what the reader sees. Two newlines: another paragraph, heading, item or quote. \v: the same block, but a new line or statement
EMPHASIS = re.compile(r"(?<!\s)\*+|\*+(?!\s)|`+|(?<![^\W_])_+|_+(?![^\W_])")   # a * between spaces is a bullet, and the _ in snake_case is a letter
TAG = re.compile(r"</?(?:b|strong|i|em|u|mark|code|span|a)\b[^<>]*>", re.I); LINK = re.compile(r"!?\[([^\[\]]*)\](?:\([^()]*\)|\[[^\[\]]*\])")
BREAK = re.compile(r"<br\s*/?>", re.I); BLOCK = re.compile(r"(?:[-+*]|\d{1,9}[.)])(?:\s|$)|#{1,6}(?:\s|$)"); RULE = re.compile(r"[-=*_\s]+"); FENCE = re.compile(r"```[^`]*$|~~~")
EDGE = re.compile(r"\v|\n\n")
def blocks(text):
    out, depth, fenced, gap = "", 0, False, ""
    for line in BREAK.sub("  \n", text).splitlines():
        quote = re.match(r"(?:\s*>)*", line)[0]; said = " ".join(line[len(quote):].split()); deeper = quote.count(">") > depth; fence = FENCE.match(said); block = not fenced and BLOCK.match(said)
        depth = quote.count(">"); fenced ^= bool(fence)
        if not said or RULE.fullmatch(said): gap = "\n\n"; continue
        if block or deeper or fence: gap = "\n\n"
        elif gap == " " and fenced: gap = "\v"
        out += gap + said.removesuffix("\\")
        gap = "\n\n" if fence or block and said[0] == "#" else "\v" if fenced or line.endswith(("  ", "\\")) or "|" in said else " "
    return out
def reading(text):
    """[what is shown, then what only the marks hold: link targets, titles, attributes]"""
    text = EMPHASIS.sub("", blocks(text)); held = [m[0] for m in TAG.finditer(text)] + [m[0][m.end(1) - m.start():] for m in LINK.finditer(text)]
    return [re.sub(r"[ \t\xa0]+", " ", html.unescape(t)) for t in (EMPHASIS.sub("", LINK.sub(r"\1", TAG.sub("", text))), *held)]

# --- 2. where a statement ends
S = r"[\s*_`'\"-]+"
IS = words("is are was were be been has have had does do did will would can could")
DONE = rf"(?:(?:re)?(?:tested|checked)|verified|validated|confirmed|proven|proved|tried|demonstrated|completed|ran|(?:has|have|been|was|were){S}run|passed|passes|pass|worked|works|succeeded)"
VERB = re.compile(rf"\b(?:{IS}|{DONE}|(?!wired\b|speed\b|need\b|feed\b)\w{{2,}}ed|built|made|done|found|left|gave|shown|seen|written|fails?)\b", re.I)
TOLD = words("that whether if say says said saying shows? showed shown proves? means? think thinks claims? claimed know knows knew believes? seen? reports? reported sure certain")   # "we cannot say that …": the denial reaches into the next clause
OPEN = re.compile(r"\b(?:until|before|once|if|unless|whether|when|after|will|must|should|shall|can|could|may|might|would)\b[^.;:!?\v\n]*$", re.I)   # "until the LEDs are wired and all checks are done": one condition for both
CONTRAST = re.compile(r"\b(?:but|(?<!\ba )while|whereas|although|though|because|plus|so(?!\s(?:far|much|many)\b))\s", re.I)       # after these the sentence says something of its own
AND = re.compile(rf"(?:\band|,)\s(?=(?:we|I|they|it|he|she|Mike)\b|(?:(?:the|our|its|their|these|those|both)\s)?(?:(?!(?:and|or|nor|also|then|now|never|not|still|thus|{IS})\b)\w+\s){{1,4}}?(?:{IS}(?:n['’]t)?|{DONE})\b)", re.I)   # "and" or a comma with a new subject
LAST = re.compile(rf"(?:\band|,(?=[^,.;:!?\v\n]*(?:[.;:!?\v\n]|$)))\s(?=(?:we\b|(?:all|every|each)\b(?!{S}{DONE})))|(?<=[\w'\"]) --?\s(?=(?:(?!--?\s)[^.;:!?\v\n])*(?:[.;:!?\v\n]|$))", re.I)   # two commas or two dashes hold an aside
CAPITAL = re.compile(r"(?<=[\w,-] )(?=(?:I|We|All|Every|Each|The|There|Our|Both|They|It|This|These|On|In|Everything|No|None|Nobody|Nothing)\b)")             # a full stop is missing. Only words that have no capital inside a sentence
ONGOING = re.compile(rf"\b(?:have|has|had|is|are|was|were|did|{TOLD}|until|before|once|if|unless|whether|when|after|and|or|nor|but|that|the|an?|of|on|with|for|to|by|in|not|no|even|never|than|\w+n['’]t) $", re.I)   # "Not All Checks" is a title, "not even I" goes on
def clauses(text):
    """The places in the text where a new statement begins, apart from the marks of blocks()."""
    sure = {m.end() for m in re.finditer(r"[.;:!?|\v\n]", text)} | {m.end() for m in CONTRAST.finditer(text)} | {m.start() for m in CAPITAL.finditer(text) if not ONGOING.search(text[:m.start()])}
    marks = sorted(sure | {0}); cut = {m.end() for m in re.finditer(r"\|", text)} | {c for c in sure if text[c - 1] not in ".;:!?|\v\n"}
    def before(m): return text[marks[bisect.bisect_right(marks, m.start()) - 1]:m.start()]   # the statement so far
    cut |= {m.end() for m in LAST.finditer(text) if not OPEN.search(before(m)) and not ("-" in m[0] and re.search(r"\w['\"]? --?\s", before(m)))}   # the second dash ends an aside
    cut |= {m.end() for m in AND.finditer(text) if not OPEN.search(before(m)) and VERB.search(re.split(rf"\b{TOLD}\b", before(m), flags=re.I)[-1])}   # without a verb before it, "and" only joins two things
    return cut

# --- 3. the wordings
KIND = r"(?:hardware|wired|wiring|breadboard|bench|physical)"
OTHER = words("quiz(?:zes)? scores? points? questions? findings? errors? problems? issues? warnings? bugs? defects? failures? faults? mistakes? remarks? blockers? complaints? doubts? trouble exceptions? delays?")   # "no errors", "3 of 12 quizzes": about something else
CLAIM = re.compile(r"\b(?:hardware[- ]verified|(?:verified|proven|confirmed) on (?:the )?(?:real )?(?:hardware|breadboard|bench)|every (?:module|lab) (?:was|has been) (?:run|tested|checked) on (?:the|a) real"
    rf"|{KIND}[- ](?:checks?|tests?|testing|review|verification)[\s:,]+(?:(?:is|are|was|were|has|have|been|now|all|successfully)\s+)*(?:pass(?:ed|es)?|succeeded|done|complete[d]?|successful)"
    rf"|(?:all|every|each)\s+(?:(?:of|the|our|its)\s+)*(?:checks?|tests?)\s+on\s+the\s+(?:real\s+)?(?:hardware|breadboard|wired bench)\s+(?:(?:is|are|was|were|has|have|been|now)\s+)*(?:pass(?:ed|es)?|succeeded|done|complete[d]?|successful))\b", re.I)
# The same in ordinary sentences: "we tested every lab on the wired bench", "on the breadboard, all labs passed", "we completed all wired checks".
# "On the bench Pi" is no claim: the ordinary tests run there, without wires
GAP = rf"(?:,?{S}(?!(?:\w+n['’]t|not|never|nobody|neither|nor|(?:no|without)(?!{S}(?:(?:any|a|single|known){S})*{OTHER}\b)|none|nothing|except|until|before|cannot|waits?|waiting|needs?|remains?|depends?)\b)[^\W_]+)"
PLACE = rf"(?:on|with|using){S}(?:(?:the|a|an|our|your|this|its){S})?(?:wired{S}(?:hardware|breadboard|bench|board|circuit|setup|(?:Raspberry{S})?Pi)|(?:(?:real|actual|physical){S})?(?:hardware|breadboard|circuit|bench(?!{S}Pi\b)))\b(?!{S}(?:simulated|missing|switched))"
ALL = rf"(?:(?:(?:all|every|each|the|our|its|their|of|these|remaining|outstanding|required|planned|final){S})+(?:\d+{S})?)?"
SAID = re.compile(rf"\b(?:{DONE}{GAP}{{0,9}}?{S}{PLACE}|{PLACE}{GAP}{{0,9}}?,?{S}{DONE}\b|(?:passed|completed|finished|did|done|made|ran|performed){S}{ALL}(?:hardware|wired|wiring|breadboard|physical){S}(?:checks?|tests?|testing|review|verification)\b|(?:hardware|breadboard)-(?:tested|checked|proven)\b)", re.I)
SUBJECT = re.compile(rf"(?:{KIND}[- ](?:checks?|tests?|testing|review|verification)|all|every|each)\b", re.I)   # the claim names what passed. The others only have the verb: "tested on …", "hardware-verified"

# --- 4. whose excuse is it?
DENIAL = re.compile(r"\b(not(?!\W+only\b)|never|nothing|no(?!\W+(?:doubt|question)\b)|none|nobody|neither|nor|cannot|without|\w+n['’]t|until|before)\b", re.I)
COUNT = re.compile(r"\b(\d+) of (?:the )?(\d+)\b"); LABEL = re.compile(rf"\b{OTHER}\s*(?::|=|-|is|was|were|gave)?\s*$", re.I)   # "Quiz score: 3 of 12"
AHEAD = re.compile(rf"\b(?:(?:will|must|should|shall|can|could|may|might|would|to|only)(?:{S}(?:only|still|now|later|first|then|also))*(?:{S}(?:be|get))?|(?:once|if|unless|whether)(?:{S}\w+){{0,6}})[\s*_`'\"-]*$", re.I)   # a plan or a condition
SMALL = r"(?:any|one|a|an|of|this|single|other|another|further|more|most|many|much|enough|even|yet|just|remaining|outstanding|required|planned|final|has|have|had|first|last|two|three|modules?|labs?|LEDs?|sensors?|or|\w*\d\w*|\w+['’]s|\w+s['’])"
OWN = re.compile(rf"\s*(?:(?:{SMALL}|all|every|each|the|our|its|their|these|those|both)\b['’]?\s*)*", re.I); OWN_NO = re.compile(rf"\s*(?:{SMALL}\b['’]?\s*)*", re.I)   # what may stand between "not" and "hardware checks". "No the checks" is not English
SAYS = re.compile(rf"\b{TOLD}{OWN.pattern}$", re.I); ABOUT = re.compile(rf"(?:\s*{IS}\b(?:\s(?:{IS}|ever|yet|still|so|far|also|actually)\b)*(?:\s\w+)?(?:\s(?:and|or)\b)?|\s+(?:n?or)\b[^.;:!?]*|\s+and\b)?\s*", re.I)
def denies(word, rest, claim):
    """Does this "not" belong to the claim? `rest` is what stands between them."""
    word = word.lower(); far = len(re.findall(r"\w+", rest)); subject = SUBJECT.match(claim)
    if re.search(r"[^\w\s*_`'’\"-]", rest) or far > 10: return False
    if SAYS.search(rest): return True
    joined = re.search(r"\band\b", rest, re.I)
    if word in ("until", "before") and joined: return far <= 8                   # "until the LEDs are wired and all hardware checks have passed"
    if subject: return bool((OWN_NO if word == "no" else OWN).fullmatch(rest)) and (word not in ("none", "nothing", "nobody") or rest.split()[:1] == ["of"])
    about = [*re.finditer(rf"\b{OTHER}\b", rest, re.I)]
    if about and (not rest[about[-1].end():].strip() or not ABOUT.fullmatch(rest[about[-1].end():])): return False
    if re.search(r"\band\s*$", rest, re.I) and (re.match(PLACE, claim, re.I) or word in ("no", "none", "nothing", "nobody", "without") and (not VERB.search(rest) or re.search(r"\b(?:left|found)\s+and\s*$", rest, re.I))): return False
    return far <= (6 if word in ("until", "before") else 8)
def excused(before, claim):
    if any(denies(m[1], before[m.end():], claim) for m in DENIAL.finditer(before)): return True
    here = re.split(r"[.;!?]", before)[-1]; subject = SUBJECT.match(claim); counts = [*COUNT.finditer(here if subject else here + claim)]
    if not subject and AHEAD.search(before) and not (claim[:8].lower() == "hardware" and re.search(r"\b(?:only|to)\s*$", before, re.I)): return True   # "only hardware-verified" is no plan
    if not counts or counts[-1][1] == counts[-1][2]: return False
    count = counts[-1]; rest = here[count.end():]
    if LABEL.search(here[:count.start()]): return False
    if subject: return bool(re.fullmatch(r"\s*(?:(?:planned|required|remaining|outstanding|final)\s+)?", rest))     # "3 of 12 all checks" counts something else
    about = re.search(rf"\b{OTHER}\b(.*)", rest, re.I)
    return ":" not in rest and not (about and (not about[1].strip() or not ABOUT.fullmatch(about[1])))

def wordings(text, name):
    lines = [m.end() for m in EDGE.finditer(text)]; edges = sorted({0, len(text), *lines, *clauses(text)}); lines = [0, *lines, len(text)]; text = text.replace("\v", " "); hits, end = [], 0
    # Every clause for itself and with the rest of its line, so that an honest one cannot swallow the claim after it. Then the whole text: a claim may begin in a heading
    parts = [*zip(edges, edges[1:]), *((e, min(l for l in lines if l > e)) for e in edges[:-1]), (0, len(text))]; found = {(m.start(), -m.end()): m for a, b in parts for r in (CLAIM, SAID) for m in r.finditer(text, a, b)}
    def before(m): return text[max(e for e in edges if e <= m.start()):m.start()]   # only its own statement
    def borrowed(m):
        """"the software passed", next line "the hardware checks wait": the verb of one statement with the words of the next. That one is judged by itself."""
        inside = [e for e in edges if m.start() < e < m.end()]
        if inside and re.match(PLACE, m[0], re.I): return bool(re.search(r"\b(?:waits?|waiting|needs?|remains?)\s*$", before(m), re.I))   # "the rest waits on the wired bench", next item "the tests passed"
        if not inside or not re.match(DONE, m[0], re.I): return False
        return "\n\n" in m[0] or bool(re.search(rf"\b{DONE}\b", text[inside[-1]:m.end()], re.I) or re.match(r"\s*[:,]|\s(?!(?:on|in|at|with|and|but|or|for|by|today|now)\b)\w", text[m.end():]))
    for _, m in sorted(found.items()):
        if m.start() >= end and not borrowed(m) and not excused(before(m), m[0]): hits.append(f"{name}: '{text[max(0, m.start() - 30):m.end()].strip()}'"); end = m.end()
    return hits
def claiming(text, name):
    """The sentences that say it."""
    return [hit for part in reading(text) for hit in wordings(part, name)]
def claims(root=None):
    """claiming() for every public text."""
    files = [((root or ROOT) / name, name) for name in PUBLIC]
    return [hit for f, name in files if f.exists() for hit in claiming(f.read_text(encoding="utf-8", errors="replace"), name)]
