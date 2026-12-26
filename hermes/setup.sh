#!/usr/bin/env bash
# Prepare the studio Pi. Run it from the course folder: bash hermes/setup.sh   (safe to run again)
set -euo pipefail
cd "$(dirname "$0")/.."; [ "$(id -u)" != 0 ] || { echo "Run this as your normal user, not as root."; exit 1; }
[ "$PWD" = "$HOME/course" ] || { echo "Clone the repository to ~/course (this is $PWD)."; exit 1; }
command -v hermes >/dev/null || { echo "Install Hermes first: see hermes/README.md, step 3."; exit 1; }
mkdir -p "$HOME/course-work"; [ -f "$HOME/course-work/settings.sh" ] || cp hermes/settings.sh "$HOME/course-work/settings.sh"
. "$HOME/course-work/settings.sh"; mkdir -p "$COURSE_TMP" "$COURSE_WORK/exam"
chmod 700 "$COURSE_WORK/exam"

echo "== packages"; sudo apt-get update -qq
sudo apt-get install -y -qq build-essential cmake libssl-dev openssl mosquitto mosquitto-clients netcat-openbsd iproute2 tcpdump rsync git python3-markdown-it python3-pygments python3-yaml python3-venv openssh-server >/dev/null
# what the browser for the visuals needs on Raspberry Pi OS Lite. "playwright install-deps" would bring 68 packages, a whole desktop's worth
sudo apt-get install -y -qq --no-install-recommends libasound2t64 libatk1.0-0t64 libatspi2.0-0t64 libgbm1 libnss3 libxcomposite1 libxdamage1 libxfixes3 libxkbcommon0 libxrandr2 >/dev/null

echo "== a browser for the visuals"              # only for hermes/scripts/visuals.py check. For this user, outside git and outside the system
python3 -m venv "$COURSE_WORK/visuals-venv"; "$COURSE_WORK/visuals-venv/bin/pip" install -q --disable-pip-version-check playwright
PLAYWRIGHT_BROWSERS_PATH="$COURSE_WORK/visuals-venv/browsers" "$COURSE_WORK/visuals-venv/bin/playwright" install --only-shell chromium >/dev/null; python3 hermes/scripts/visuals.py browser

echo "== the students' own account"            # no password, no sudo, and no way into your home folder
id student >/dev/null 2>&1 || sudo useradd --create-home --shell /bin/bash student
getent group coursebox >/dev/null || sudo groupadd coursebox
sudo usermod -aG coursebox student; sudo usermod -aG coursebox "$USER"
sudo install -d -o "$USER" -g coursebox -m 2770 "$COURSE_BOX"; chmod o-rwx "$HOME"
[ -f "$HOME/.ssh/coursebox" ] || { mkdir -p -m 700 "$HOME/.ssh"; ssh-keygen -q -t ed25519 -N "" -C coursebox -f "$HOME/.ssh/coursebox"; }
sudo install -d -o student -g student -m 700 /home/student/.ssh
sudo install -o student -g student -m 600 "$HOME/.ssh/coursebox.pub" /home/student/.ssh/authorized_keys
echo 'umask 002' | sudo tee /home/student/.bash_profile >/dev/null; sudo chown student:student /home/student/.bash_profile
ssh -i "$HOME/.ssh/coursebox" -o StrictHostKeyChecking=accept-new -o BatchMode=yes student@localhost true && echo "student account answers"

echo "== git"; git config pull.ff only; git config core.hooksPath hermes/hooks
if ! git config user.email >/dev/null; then      # the agents commit under your name, with GitHub's private address
  who=$(gh api user --jq '"\(.id)+\(.login)@users.noreply.github.com \(.login)"') || { echo "Sign in first: gh auth login"; exit 1; }
  git config user.email "${who%% *}"; git config user.name "${who##* }"
fi
echo "commits as $(git config user.name) <$(git config user.email)>"
echo "== roles"; python3 hermes/scripts/make_profiles.py
echo "== board"
hermes kanban boards create course --name "Pi course" --default-workdir "$HOME/course" 2>/dev/null || true
hermes config set kanban.max_in_progress 2 >/dev/null; hermes config set kanban.max_in_progress_per_profile 1 >/dev/null; hermes config set kanban.auto_decompose false >/dev/null
hermes -p course-lead tools enable kanban >/dev/null 2>&1 || true
grep -q course-work/settings.sh "$HOME/.profile" 2>/dev/null || echo '[ -f "$HOME/course-work/settings.sh" ] && . "$HOME/course-work/settings.sh"' >> "$HOME/.profile"
echo; echo "Done. Now run: sudo reboot   (Hermes' background service only gets its new permissions at a restart.) Then: cd ~/course && bash hermes/preflight.sh"
