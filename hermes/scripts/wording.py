"""Does a text say that the hardware was checked? gate.py and pipeline.py ask before anything is sent. Whether it is true stands in the records: `wired.py claim`.
This is a list of wordings: it catches the usual ones, and there will always be others. So no hit does not mean that a text is true.
  1. reading()   the text as a reader sees it. A line end inside a paragraph is a space, so wrapping a sentence never changes the answer
  2. CLAIM, SAID the wordings
  3. excused()   "not", "none", a plan, a condition or a count excuses a claim only if every word from there to the claim is one we know, or an adverb, and all of them make one verb group
Section 3 lists what is allowed, not what is forbidden. A list of forbidden joins is never complete: "Nobody reported any missing pages and the course
is hardware-verified" went through one. Here an unknown word means: refused. So an honest sentence with unusual words can be refused as well. That costs a
rewording, a false claim costs more. Short sentences always go out: "3 of 12 wired checks passed", "The labs are not currently hardware-verified"."""
import html, re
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

# --- 2. the wordings
S = r"[\s*_`'\"-]+"
DONE = rf"(?:(?:re)?(?:tested|checked)|verified|validated|confirmed|proven|proved|tried|demonstrated|completed|ran|(?:has|have|been|was|were){S}run|passed|passes|pass|worked|works|succeeded)"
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
SAID = [re.compile(rf"\b(?:{one})", re.I) for one in (rf"{DONE}{GAP}{{0,9}}?{S}{PLACE}", rf"{PLACE}{GAP}{{0,9}}?,?{S}{DONE}\b", rf"(?:passed|completed|finished|did|done|made|ran|performed){S}{ALL}(?:hardware|wired|wiring|breadboard|physical){S}(?:checks?|tests?|testing|review|verification)\b", r"(?:hardware|breadboard)-(?:tested|checked|proven)\b")]
SUBJECT = re.compile(rf"(?:{KIND}[- ](?:checks?|tests?|testing|review|verification)|all|every|each)\b", re.I)   # the claim names what passed. The others only have the verb: "tested on …", "hardware-verified"

# --- 3. whose excuse is it?
# Every pattern describes the whole way from the excuse to the claim, on the text from plain(): one space after each word. No full stop, colon or unknown word fits in.
def w(*parts): return rf"(?:{words(*parts)} )"
EVEN = r"(?:even )?"; NUMBER = r"\w*\d\w*"
# A verb group: at most one finite verb, then the forms that can follow it, adverbs between them. So "what we did not do was tested on the bench" ends at "was"
IS = w("is are was were has have had having do does did gets get got")
TURNS = "only merely simply solely exclusively purely mainly mostly largely chiefly primarily partly partially hardly barely scarcely rarely surprisingly accidentally coincidentally wrongly falsely badly poorly superficially" \
    r" carelessly hastily un\w+ly in(?:correct|complete|adequate|sufficient)ly improperly"                              # after these "not" no longer denies: "not only tested", "not badly tested"
NO_ADVERB = "tally rally dally sully bully belly jelly gully ally rely reply fly imply comply multiply (?:mis|re)?apply (?:re)?supply family assembly anomaly monopoly butterfly italy july emily molly sally polly billy kelly" \
    " friendly orderly lively lovely lonely silly ugly holy early daily weekly monthly hourly nightly timely elderly curly smelly bubbly wobbly costly deadly likely sickly surly chilly oily bodily cowardly scholarly worldly homely stately unruly"
# Adverbs we know. Only two of these may be joined by "and": in "did not tally and subsequently tested", "and" begins another statement
SURE = words("currently presently previously formerly recently lately finally eventually subsequently initially originally ultimately immediately independently separately individually personally manually automatically physically electrically mechanically visually"
    " formally officially publicly explicitly expressly specifically necessarily entirely wholly completely fully totally thoroughly comprehensively exhaustively extensively properly correctly adequately sufficiently appropriately rigorously carefully closely"
    " systematically methodically consistently continuously repeatedly regularly reliably conclusively definitively definitely certainly positively actually really truly genuinely honestly strictly technically practically directly successfully satisfactorily"
    " safely securely objectively externally internally locally remotely jointly collectively empirically experimentally scientifically probably possibly presumably apparently")
# plain() marks each word in -ly once: \x01 for one that we know, \x02 for any other that can be an adverb. With the lists inside the patterns, loading this file took 10 seconds
LISTED = re.compile(rf"\b{SURE}(?= |$)", re.I); OTHER_LY = re.compile(rf"\b(?!{words(TURNS, NO_ADVERB)} )\w+ly(?= |$)", re.I); KNOWN_LY = r"(?:\w+\x01 )"; LY = r"(?:\w+\x02 )"
ADVERB = rf"(?:{KNOWN_LY}(?:and {KNOWN_LY})*|(?<=even )(?:partly|partially) |{w('ever yet still also even already now today once')}|(?:so far|as yet|right now|to date|in fact|in any way|by any means|at present|anywhere near|at (?:this|the) (?:point|time|moment|stage)) )"
# A word in -ly that we do not know may stand directly before the claim, or be joined by "or": "not photographically tested". There no verb fits, so it cannot end a statement
ADVERBS = rf"(?:{ADVERB}(?:or )?|{LY}or )*"; LAST = rf"{ADVERBS}{LY}?"
REST = rf"(?:(?:be|been|had|get|got) {ADVERBS})?(?:being {ADVERBS})?{LY}?"
SOME_IS = rf"(?:{ADVERBS}{IS}{ADVERBS}{REST})"; ANY_IS = rf"(?:{ADVERBS}(?:{IS}{ADVERBS})?{REST})"      # after "nobody", "no lab", "if the labs"
BE = rf"(?:{ADVERBS}(?:(?:have|having) {ADVERBS})?(?:{LY}(?=be(?:en|ing)? ))?{REST})"                                               # after "not", "will be": the finite verb stands before
THE = w(r"the our its their his her my your these those this a an any some both \w+['’]s"); KNOWN = w(rf"{NUMBER} one two three single other another further more new first last open known planned required remaining outstanding final whole entire real physical wired")
NOUN = w("labs? modules? lessons? chapters? parts? tutorials? quiz(?:zes)? exercises? demos? examples? programs? solutions? starters? courses? releases? versions? websites? sites? code software LEDs? sensors? buttons? circuits? boards? breadboards? bench raspberry pis? hardware wiring checks? tests? steps? tasks?"); NAME = "(?:mike |hermes )"
BARE = rf"{KNOWN}*{NOUN}(?:{NOUN}|{NUMBER} )*(?:of {THE}?{KNOWN}*{NOUN}(?:{NUMBER} )?)?"                             # "Raspberry Pi", "module 20", "TMP102 sensors", "part of the course"
QUANTITY = rf"(?:(?:(?:all|both) (?:of )?|(?:one|any|each|many|most|enough|some) of ){THE}|(?:one|a single|all|every|each|any|both|many|most|enough) )"; THING = rf"(?:(?:{QUANTITY}|{THE})?{BARE}|{NAME})"; WHO = rf"(?:{THING}|{w('we I they it he she you this anybody anyone somebody someone')})"
ISSUE = rf"{KNOWN}*{OTHER} {SOME_IS}"                                      # "no open findings were verified": only with its own verb
MADE = w("built wired run tested checked verified compiled connected assembled soldered simulated flashed tried"); CHAIN = rf"(?:{MADE}(?:and |or {LAST}))?"      # "not built and tested"
ALSO = rf"(?:{CHAIN}|(?:{MADE}|{w('fixed repaired closed changed')})(?:them |it |{THING}|{THE}?{KNOWN}*{OTHER} )or )"                                  # "not fixed the findings or verified them"
NOT = r"\b(?:not|never|cannot|\w+n['’]t) "; NO_LONGER = r"\bno longer "
DENIED = rf"(?:(?:{NOT}|{NO_LONGER}){BE}|(?<!\bis )(?<!\bare )(?<!\bwas )(?<!\bwere )\b(?:never|no longer) {ANY_IS})"      # "the labs never were tested": here the finite verb may follow
NOBODY = r"\b(?<!: )(?:nobody|no one|nothing|none) (?:of us |here |else |in (?:this|the) (?:course|module) )?"
NONE = rf"(?:{NOBODY}{ANY_IS}|\bno (?:{BARE}(?:(?:that|which) (?:we |I |they )?{ANY_IS}{MADE}?)?{ANY_IS}|{ISSUE})|(?<!\bis )(?<!\bare )(?<!\bwas )(?<!\bwere )(?<!\bhave )(?<!\bhas )(?<!\bwith )\bno {BARE}(?:(?:and|or|nor) (?:no )?{BARE})+{SOME_IS}" \
    rf"|\bnone of (?:{THING}|{w('this it them these those us')}){ANY_IS}|\bnone of {THING}(?:(?:and|or) {THE}?{BARE})+{SOME_IS}|\bneither (?:{THING}(?:nor {THING})*)?{ANY_IS}|\bnor (?:{SOME_IS}{WHO}|{THING})?{ANY_IS})"
THAT = r"(?:(?:that|whether|if) (?!\w+(?<!s) (?:and|or) ))"                 # not "that lab and …"
LATER = r"(?:(?:yet|so far|for sure) (?=that|whether|if))?"; MAY = w("can could may will would should") + "?"; SAY = "say claim know mean think believe show prove report confirm state write saying claiming"
TELL = rf"(?:{DENIED}(?:{w(SAY)}|(?:the case |{w('said claimed known shown proven proved reported confirmed stated written sure certain true clear correct')})(?=(?:yet |so far |for sure )?(?:that|whether|if) )){LATER}" \
    rf"|{NOBODY}{ANY_IS}{MAY}{w(SAY, 'says said claims claimed knows knew means thinks believes believed shows showed shown proves proved reports reported confirms confirmed states stated writes wrote')}{LATER}" \
    rf"|\bno {w('proof evidence claim sign record guarantee confirmation statement')}(?:(?:is|was|exists|has been) (?:made |given )?)?{LATER}|\b(?:unknown|unclear|uncertain|open) (?=whether|if))"
IF = r"\b(?:until|before|once|if|unless|whether) "; IF_READY = r"\b(?:until|before|once|if|unless) "; READY = rf"(?:{w('wired connected ready built done soldered assembled there complete finished')}and )"
WILL = rf"\b(?:(?:will|should|could|may|might|would|shall) {{0}}(?:be |get |have )|(?:must|can) {{0}}(?:be |get )|{w('have has had need needs is are yet left ready wait waits waiting remain remains going supposed due')}(?:still |yet )?to {{0}}(?:be |get ))".replace("{0}", rf"(?:{w('only later first then soon next')}|{ADVERB}|{LY})*")
COUNT = r"\b(\d+) of (?:the |our |these )?(\d+) "
# a claim that only has the verb: "tested on the wired bench", "hardware-verified"
VERB = re.compile("(?:" + "|".join((
    rf"{NONE}{CHAIN}", rf"{NOT}(?:(?:even {WHO}|{EVEN}{QUANTITY}{BARE}){ANY_IS}|{BE}(?:all|both) {BE}){CHAIN}", rf"{NOT}{WHO}(?:that|who|which) {ANY_IS}",
    rf"{TELL}(?:{THAT}?{WHO}{ANY_IS}|{THAT}{THING}(?:and|or) {THE}?{BARE}(?:are |were |have ){BE}){CHAIN}",
    rf"{IF}{WHO}{ANY_IS}{CHAIN}", rf"{IF_READY}{WHO}{ANY_IS}{READY}{WHO}?{ANY_IS}{CHAIN}", r"\b(?:until|before|if|unless|whether) ", rf"{WILL}{BE}{CHAIN}", rf"\bwithout {w('ever having being')}{BE}")) + ")$", re.I)
WORD = re.compile(rf"{NOT}(?:say |write |claim |call {WHO})$", re.I)      # do not say "hardware-verified"
CALLED = re.compile(rf"(?<= ){w('considered called marked labelled labeled listed described regarded treated declared')}(?:as )?$", re.I)      # "is marked as hardware-verified" says "is hardware-verified"
NOT_VERB = re.compile(rf"{DENIED}{ALSO}$", re.I); NOBODY_DID = re.compile(rf"{NONE}$", re.I)   # "there is no lab that was not tested" says the opposite of "not tested"
# These look like one verb group and are two statements: "we did not run and tested ...", "the labs that are not now have been tested ..."
BE_FORM = r"(?:is|are|was|were)(?:n['’]t)?"; WAS_RUN = re.compile(rf"\b(?:{BE_FORM}|(?:has|have|had)(?:n['’]t)?|be|been|being) (?:not |never |{ADVERB})*run and $", re.I); ARE_NOT_HAVE = re.compile(rf"\b(?:{BE_FORM} (?:not |never |no longer )?|(?:not|never) {BE_FORM} ){ADVERBS}(?:have|having) ", re.I)
def two(before): return before.lower().endswith(" run and ") and not WAS_RUN.search(before) or bool(ARE_NOT_HAVE.search(before))
COUNT_VERB = re.compile(rf"{COUNT}(?:(?:{BARE}{ANY_IS}|{ISSUE})(?:(?:, |- )?all )?|{SOME_IS}){CHAIN}$", re.I)
COUNT_INSIDE = re.compile(rf"(?:{DONE} |{PLACE} (?:, )?)(?:only |just |the |our )*{COUNT}{BARE}(?:so far |(?:, |- )?all )?(?:{PLACE}|{ANY_IS}{DONE})", re.I)   # "tested 3 of 12 labs on …", "on …, 3 of 12 labs passed"
# a claim that also names what passed: "all hardware checks passed"
MINE = rf"(?:{EVEN}(?:(?:{QUANTITY}|{THE}){KNOWN}*|\d+ )?)"
SUBJECT_TOO = re.compile("(?:" + "|".join((
    rf"(?<!\bor ){NOT}(?:yet )?{MINE}", rf"\bno (?:{KNOWN}|{w('lab module LED sensor button')}|\w+['’]s )*(?:(?:or|nor) {KNOWN}*)?", rf"\bnone of {MINE}", rf"\bneither (?:of )?{MINE}", rf"\b(?:neither {THING})?nor {MINE}",
    rf"{TELL}{THAT}?{MINE}", rf"\b(?:until|before|unless|whether) {MINE}", rf"{IF_READY}{WHO}{ANY_IS}{READY}{MINE}")) + ")$", re.I)
COUNT_SUBJECT = re.compile(rf"{COUNT}{w('planned required remaining outstanding final real physical')}*$", re.I); LABEL = re.compile(rf"\b{OTHER}\s*(?::|=|-|is|was|were|gave)?\s*$", re.I)   # "Quiz score: 3 of 12"
ASIDE = re.compile(rf" (?:-|,) (?:(?:not even the (?:first|last)|wired or not|all in (?:part|module) \d+|as of today|or not yet|(?:un)?fortunately) |{ADVERB}|{LY})(?:-|,) ", re.I)
def plain(text):
    """One space between words, no quotes, commas and dashes as words of their own, without the asides that we know."""
    text = re.sub(r"[\"“”*_`]|(?<!\w)['’]|['’](?!\w)", "", text); text = re.sub(r"\((planned|required|yet|still|\w+ly)\)", r"\1", text)
    text = re.sub(r"(?<=\w)-(?=\w|$)", " ", re.sub("[\x01\x02]", "", text)); text = re.sub(r"\s+", " ", re.sub(r"\s--?\s|\s*[–—]\s*", " - ", text).replace(",", " , "))
    return ASIDE.sub(" ", OTHER_LY.sub("\\g<0>\x02", LISTED.sub("\\g<0>\x01", text)))
def partly(count): return bool(count) and int(count[1]) < int(count[2])      # "12 of 12" is the claim itself
def excused(before, claim, after=""):
    before = plain(before)[-400:]; claim = plain(claim)
    if SUBJECT.match(claim): count = COUNT_SUBJECT.search(before); return bool(SUBJECT_TOO.search(before)) or partly(count) and not LABEL.search(before[:count.start()])
    if partly(COUNT_INSIDE.fullmatch(claim)): return True
    place = re.match(PLACE, claim, re.I)
    if place and not re.fullmatch(rf" (?:, )?{ANY_IS}{DONE}", claim[place.end():], re.I): return bool(re.search(NOT + "$", before, re.I))      # "no LED on the breadboard broke and all labs passed": two statements
    if claim.lower() == "hardware verified":
        if WORD.search(before): return True
        before = CALLED.sub("", before)
    if two(before): return False
    if denied := NOT_VERB.search(before): return not NOBODY_DID.search(before[:denied.start()])
    if NOBODY_DID.search(before) and re.match(r"\s+(?:(?:has|have|was|were|is|are) )?(?:fail\w*|br[eo]\w+|crash\w*)\b", after, re.I): return False   # "no lab tested on the wired bench failed"
    return bool(VERB.search(before) or claim.lower().startswith("pass ") and re.search(r"\b(?:will|must|should|shall|can|could|may|might|would|to) $", before, re.I)) or partly(COUNT_VERB.search(before))

TAKEN = re.compile(rf"(?:\b{DONE} (?:(?:only |just )?{COUNT}{BARE}|{THING}|it |them )?(?:so far |twice )?|\b(?:waits?|waiting|needs?|remains?) (?:only )?|{NOT}{BE}{w('run test build check try verify start use flash')}(?:{THING}|it |them )?)$", re.I)
def elsewhere(before, claim, after, crossed):
    """True if these words only look like one statement, because a verb and a place stand near each other. Whatever they really belong to is judged by itself."""
    verb = re.match(DONE, claim, re.I)
    if verb and re.search(rf"\b{DONE}\b", claim[verb.end():], re.I): return True          # "the tests passed and the labs will be tested on the wired bench": the nearest verb decides
    if verb and re.search(r"\b(?:hardware|breadboard)[- ]$", before, re.I): return True    # the end of "hardware-verified"
    if re.match(PLACE, claim, re.I): return claim[0].islower() and bool(TAKEN.search(plain(before)))             # "we have not tested the labs on the wired bench and the quizzes passed": the place is taken
    if re.search(r"\s(?:On|With|Using) (?:the|a|our) [\w ]+$", claim) and after.startswith(","): return True      # "… passed On the wired bench, nothing …": a full stop is missing
    new = crossed or not re.search(PLACE, claim, re.I) and re.match(r"\w+\s(?:(?:--?|[–—])\s|(?:The|All|Every|Each|Our)\s)", claim)      # "the software passed - the hardware checks wait"
    return bool(verb and new and ("\n\n" in claim or re.match(r"\s*[:,]|\s(?!(?:on|in|at|with|and|but|or|for|by|today|now)\b)\w", after)))

def wordings(text, name):
    edges = [0, *(m.end() for m in EDGE.finditer(text)), len(text)]; text = text.replace("\v", " "); found = set(); hits, end = [], 0
    for r in (CLAIM, *SAID):                                                # from every place where one can begin: an honest claim must not swallow the next one
        for start, stop in {*zip(edges, edges[1:]), (0, len(text))}:       # every block for itself, then the whole text: a claim may begin in a heading
            while m := r.search(text, start, stop): found.add((m.start(), m.end())); start = m.start() + 1
    for a, b in sorted(found, key=lambda f: (f[0], -f[1])):
        before = text[max(e for e in edges if e <= a):a][-1000:]; claim, after = text[a:b], text[b:b + 40]      # before: only its own block, and excused() reads 400 characters of it
        if a >= end and not elsewhere(before, claim, after, any(a < e < b for e in edges)) and not excused(before, claim, after): hits.append(f"{name}: '{text[max(0, a - 30):b].strip()}'"); end = b
    return hits
def claiming(text, name):
    """The sentences that say it."""
    return [hit for part in reading(text) for hit in wordings(part, name)]
def claims(root=None):
    """claiming() for every public text."""
    files = [((root or ROOT) / name, name) for name in PUBLIC]
    return [hit for f, name in files if f.exists() for hit in claiming(f.read_text(encoding="utf-8", errors="replace"), name)]
