# Move the course to Hermes

About an hour of your time, most of it waiting. You need both Raspberry Pis, two microSD cards or an SSD, and your laptop.

> **Which Pi does what?** The **bench** must be a Raspberry Pi 4B, because the course is written for it. The **studio** should have 4 GB of memory or more.

## 1. Bench Pi
1. Flash **Raspberry Pi OS Lite (64-bit)** with Raspberry Pi Imager. The Lite version is under **Raspberry Pi OS (other)**. In the Customisation steps: hostname `bench`, user `pi`, your Wi-Fi, SSH on with a password.
2. Boot it, log in, and run:
   ```
   sudo apt update && sudo apt full-upgrade -y
   sudo apt install -y build-essential cmake libssl-dev openssl i2c-tools gpiod mosquitto mosquitto-clients python3 rsync iproute2 netcat-openbsd
   sudo raspi-config nonint do_i2c 0
   sudo usermod -aG gpio,i2c pi && sudo reboot
   ```
3. Don't wire anything yet. The lead asks you when it needs the breadboard. Never put a key or token on this Pi.

## 2. Studio Pi
1. Flash the same system: hostname `studio`, your own user name, SSH on. Boot from a USB SSD if you have one: building all day wears a microSD card.
2. Log in and run `sudo apt update && sudo apt full-upgrade -y && sudo apt install -y git gh`.

## 3. Hermes and your accounts (on the studio)
```
curl -fsSL https://hermesagent.com/install.sh | bash
hermes auth add openai-codex                  # sign in with ChatGPT
hermes auth add anthropic --type api-key      # paste a key from console.anthropic.com
hermes gateway install
```

| Account | Use | Why |
|---|---|---|
| Anthropic | **API key** from the Console, with a monthly spend limit | Hermes' own documentation says a Claude Pro plan can't be used this way, and a Max plan is charged as extra usage, not from its allowance |
| OpenAI | **ChatGPT sign-in**, or an API key | Both work. With an API key: `hermes auth add openai-api --type api-key`, then set `OPENAI_ROUTE="openai-api"` in `~/course-work/settings.sh` after step 5 and run setup again |
| Google | Optional: the program `agy` (Antigravity CLI) in `~/.local/bin`, signed in once | The second reader, and drafts of visuals. Without it, reviews and visuals go on and say that it was missing |

> **Set the spend limit before the first run.** The writer is the expensive role. Let one module go through, look at the real cost in both consoles, then decide how many to queue.

## 4. Let the studio reach the bench
```
ssh-keygen -t ed25519 -N "" -f ~/.ssh/bench
printf 'Host bench\n  HostName bench.local\n  User pi\n  IdentityFile ~/.ssh/bench\n' >> ~/.ssh/config
ssh-copy-id -i ~/.ssh/bench.pub bench && ssh bench uname -a
```

## 5. The project
```
gh auth login                                 # best: a token that can reach only this repository
gh auth setup-git
gh repo clone mf0zz13/pi-iot-networking-cpp ~/course
cd ~/course && bash hermes/setup.sh
```
Restart the studio with `sudo reboot`: logging out is not enough, because Hermes' background service keeps its old permissions until then. Log in again and run:
```
cd ~/course && bash hermes/preflight.sh
```
Every line should say `ok`. If the browser for the visuals doesn't start, run `bash hermes/setup.sh` again: it installs what is missing. It makes six tiny model calls to prove that each role can answer.

## 6. Hand over
```
hermes -p course-lead
```
Paste the text from `hermes/PROMPT.md`. From then on you talk to the lead. Optional: `hermes gateway setup` connects Telegram, Signal or another messenger, so that you can answer from your phone.

## Living with it

| You want to | Do |
|---|---|
| Know where things stand | Ask the lead for "status", or `python3 hermes/scripts/pipeline.py status` |
| See every card | `hermes kanban --board course list` |
| Stop everything now | `hermes gateway stop` |
| Go on | `hermes gateway start` |
| Read the course on your network | `cd ~/course/site && python3 build.py && python3 -m http.server -d dist 8000`, then open `http://studio.local:8000` |
| Allow reboots of the bench | In `~/course-work/bench.json`: `"allow": ["reboot"]` |

The website on claude.ai stays as it is: Hermes can't update it.

## What was tested, and what was not
Tested on a clean Linux account with Hermes 1.0.6 from 24 December 2026: setup, all roles and their skills, creating a module's cards twice without duplicates, real workers against a pretend model, the student account being locked out of the project, a review handoff between two roles, one module from hidden task to merge, and the commit hook.

**Not tested:** anything on a Raspberry Pi, real answers from the six models, `hermes gateway install`, and how much one module costs.
