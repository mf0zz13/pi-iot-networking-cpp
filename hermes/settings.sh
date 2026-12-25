# Settings for this machine. Copy to ~/course-work/settings.sh and change there; that copy wins and is never committed.
export COURSE_WORK="$HOME/course-work"          # worktrees, builds, hidden tasks. Put it on a USB SSD if you have one
export COURSE_TMP="$COURSE_WORK/tmp"            # not /tmp: Raspberry Pi OS keeps that in memory
export COURSE_BOX="/srv/coursebox"              # the students' sealed rooms
export COURSE_BENCH="bench"                     # ssh name of the Pi with the breadboard
export OPENAI_ROUTE="openai-codex"              # openai-codex = ChatGPT sign-in, openai-api = API key
export ANTHROPIC_ROUTE="anthropic"              # an API key from console.anthropic.com
