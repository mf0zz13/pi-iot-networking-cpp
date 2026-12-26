#!/usr/bin/env bash
# Is everything ready? Changes nothing. Add --no-models to skip the six short model calls.
cd "$(dirname "$0")/.."; [ -f "$HOME/course-work/settings.sh" ] && . "$HOME/course-work/settings.sh"
fail=0; t() { if out=$(eval "$2" 2>&1); then printf 'ok    %s\n' "$1"; else printf 'FAIL  %s\n      %s\n' "$1" "$(printf '%s' "$out" | tail -2 | tr '\n' ' ')"; fail=1; fi; }
w() { if out=$(eval "$2" 2>&1); then printf 'ok    %s\n' "$1"; else printf 'warn  %s\n      %s\n' "$1" "$(printf '%s' "$out" | tail -2 | tr '\n' ' ')"; fi; }
# The answer must not stand in the question: hermes prints the question too, also when the model never got it
asks() { local a; a=$(timeout 180 hermes -p "$1" chat "${@:2}" -q 'What is six times seven? Reply with the number in digits and nothing else.' 2>&1) && grep -qw 42 <<<"$a" || { echo "$a"; return 1; }; }
t "64-bit system"                          '[ "$(uname -m)" = aarch64 ]'
t "at least 3.5 GB memory"                 '[ $(awk "/MemTotal/{print int(\$2/1024)}" /proc/meminfo) -ge 3500 ]'
t "at least 15 GB free for the work"       '[ $(df -Pm "$COURSE_WORK" | awk "NR==2{print \$4}") -ge 15000 ]'
t "you are in the group coursebox"         'id -nG | grep -qw coursebox'
t "the student account answers"            'ssh -i ~/.ssh/coursebox -o BatchMode=yes student@localhost true'
t "the student cannot read the course"     '! ssh -i ~/.ssh/coursebox -o BatchMode=yes student@localhost "ls $HOME/course" 2>/dev/null'
t "the student cannot read hidden tasks"   '! ssh -i ~/.ssh/coursebox -o BatchMode=yes student@localhost "ls $COURSE_WORK/exam" 2>/dev/null'
t "the bench Pi answers"                   'python3 hermes/scripts/bench.py facts'
t "git knows who commits"                  'git config user.email && git config user.name'
t "GitHub accepts a push"                  'git push --dry-run origin HEAD:main'
t "the course builds here (module 04)"     'b=$(mktemp -d "$COURSE_TMP/build-preflight.XXXXXX"); BUILD_ROOT="$b" code/check.sh 04 solution; r=$?; rm -rf "$b"; [ $r = 0 ]'
t "the gateway runs (it starts the cards)" 'hermes gateway status | grep -qiE "running|active"'
t "background work survives logout"        '[ "$(loginctl show-user "$USER" -p Linger --value)" = yes ]'
for p in reviewer checker; do t "course-$p has the skill for reviews" "[ -f ~/.hermes/profiles/course-$p/skills/devops/sdlc-review/SKILL.md ] || { echo 'sdlc-review is missing: run make_profiles.py'; false; }"; done
t "the browser for the visuals starts"       'python3 hermes/scripts/visuals.py browser'
w "the second reader (agy) is signed in"   'python3 hermes/scripts/second_reader.py --check'      # reviews go on without it
if [ "${1:-}" != --no-models ]; then for p in lead writer; do t "course-$p gets an answer from its model" "asks course-$p"; done
for p in reviewer checker; do t "course-$p loads the skill for reviews and answers" "asks course-$p -s sdlc-review"; done      # that is how the board starts a review
for p in luna haiku; do t "course-$p works in its sealed room" "cd $COURSE_BOX && timeout 180 hermes -p course-$p chat -q 'Run whoami in the terminal and reply with its output only.' | grep -q student"; done; fi
[ $fail = 0 ] && echo "All good. Paste hermes/PROMPT.md into: hermes -p course-lead" || echo "Fix the lines marked FAIL, then run this again."; exit $fail
