# Switch in one step, and have a way back

**Where we are.** The device can tell your update from a forged one. What is left is the riskiest minute in its life: replacing the program that runs it. In module 20 you replaced a file safely with write, fsync, rename. The same idea now has to work for a whole release, and it needs something new: a way back when the new version turns out to be bad.

## Never repair the bridge you stand on

A road crew that has to replace a bridge builds the new one next to the old one. Traffic keeps using the old bridge. When the new one is finished, the signs are turned. If it creaks, you turn the signs back.

The tempting way is to copy the new program over the old one. Then there is a moment when the file is half old, half new. If the power fails right there, the device has no working program, and nobody within a hundred kilometres can fix it. So we keep releases side by side, and we have a sign:

```text
/opt/sentinel/
   releases/1.0.0/sentinel
   releases/1.1.0/sentinel
   current   ->  releases/1.1.0     the sign
   previous  ->  releases/1.0.0     the way back
   highest       1.1.0              the memory (lesson 4)
```

> **Key term — symbolic link:** a small file system entry that contains nothing but a path. Whoever opens it lands at that path. `ln -s TARGET NAME` makes one, and `ls -l` shows it with an arrow.

> **Key term — A/B update:** the new version is installed beside the running one, and a single step decides which of them is used.

The unit file says `ExecStart=/opt/sentinel/current/sentinel`. systemd follows the link when it starts the program. A program that is already running notices nothing. So an update is: unpack beside, turn the sign, restart the service.

## Turning the sign without a gap

A link can't be edited. You have to replace it, and there are two ways:

| Way | Between the two steps | If the power fails there |
|---|---|---|
| delete `current`, create it again | there is no `current` | the device never starts again |
| create `.current.tmp`, rename it to `current` | the old `current` is still there | the old version runs |

`rename()` replaces an existing name in one step. You used that for the spool's file. It works on links in the same way.

The complete switch has five steps, and each one is there because of a certain moment without power:

1. **Get the new files onto the card.** The Linux call `syncfs(fd)` writes out everything that is still waiting in memory for one file system: the one that holds the open file or folder `fd`. Without it, the link could reach the card before the program does.
2. **`previous` → the old release.**
3. **`current` → the new release.**
4. **fsync the directory** after each of the two renames, as in module 20.
5. Restart the service.

Why `previous` before `current`? Say the power fails between 2 and 3. Both links name the old release, the old version runs, and the update can be repeated. The other way round, `current` would name 1.2.0 and `previous` still 1.0.0. A rollback would go back two versions.

> **Pi 4B limit:** The microSD card stores data in its own time and is slow at confirming it. A sync may take a noticeable moment. That is no problem for something that happens once a month. Two or three releases of a few hundred kilobytes also cost nothing on a 16 GB card. Space is cheap here, and a trip to the device is not.

## The way back

Going back is turning the sign again: `current` becomes what `previous` names. Three details:

- `previous` stays as it is. Then both links name the same release, and a second rollback sees that and refuses. Otherwise it would jump forward into the broken version again.
- If there is no `previous`, or its folder has been deleted, the rollback does nothing and says so.
- No signature is checked. The old release was checked when it came in, and it is already here.

Who decides that the new version is bad? You are not there. But lesson 2 has built the judge. A bad release crashes, or never sends `READY=1`, or hangs. In all three cases systemd counts a failure and tries again. The unit file limits the tries:

```ini
[Unit]
StartLimitIntervalSec=120
StartLimitBurst=3
OnFailure=sentinel-rollback.service

[Service]
TimeoutStartSec=30
TimeoutStartFailureMode=kill
```

At most three starts in 120 seconds. After that systemd gives up, and `OnFailure=` starts another unit, which runs the rollback and starts the service again. `TimeoutStartSec=` says how long systemd waits for `READY=1`, and `TimeoutStartFailureMode=kill` what happens to a program that lets the time pass: SIGKILL, at once.

How long does that take? A release that crashes at once is replaced after about 6 seconds: three tries with `RestartSec=2` after each. A release that never sends `READY=1` costs 30 seconds and the pause each time. Three tries then take almost 100 seconds, which still fits into the 120.

The word `kill` is there because of that sum. Without it, systemd sends SIGTERM first. A program that catches signals with `signalfd` and then hangs doesn't react to SIGTERM, so each try would last another `TimeoutStopSec=10`. Three tries would need 126 seconds. By the time of the fourth start, the first is more than 120 seconds old and no longer counts. The limit is never reached, and the device tries the broken release for ever. If you change one of these numbers, do the sum again.

> **Common mistake:** Believing that `OnFailure=` waits until systemd has given up. It fires after **every** failure, the first one included. So our rollback unit begins with a question: `ExecCondition=/usr/bin/systemctl is-failed --quiet sentinel.service`. While a restart is still planned, the service does not count as failed, and the rollback is skipped.

These are the important lines of the rollback unit:

```ini
[Service]
Type=oneshot
User=sentinel-update
ExecCondition=/usr/bin/systemctl is-failed --quiet sentinel.service
ExecStart=/usr/local/bin/sentinel-updater rollback /opt/sentinel
ExecStartPost=+/usr/bin/systemctl reset-failed sentinel.service
ExecStartPost=+/usr/bin/systemctl --no-block start sentinel.service
ReadWritePaths=/opt/sentinel
```

| Line | Meaning |
|---|---|
| `Type=oneshot` | the program does one job and ends. That is success, not a crash |
| `ExecCondition=` | runs first. If it fails, the unit is skipped |
| `ExecStartPost=` | runs afterwards, and only if `ExecStart=` succeeded |
| `+` in front of a command | this command runs as root, without the walls. The program in `ExecStart=` still runs as `sentinel-update` |
| `reset-failed` | sets the count of starts back to zero, or the limit would refuse the next start |
| `ReadWritePaths=` | the exception to `ProtectSystem=strict` for a folder that is not a state directory |

The update unit, `sentinel-update.service`, is built in the same way. It has one more line, `EnvironmentFile=`, which reads variables from a file. That is where it finds the address of the manifest.

One more trap: the tool that rolls back must not be part of what gets replaced. The updater is a separate program in `/usr/local/bin`. If a bad release contained the only updater, there would be nothing left to repair it with.

This judge has limits too. A release that runs for ten minutes and then crashes never uses up three starts in two minutes. A release that crashes the kernel starts at zero after each reboot, because systemd keeps the count in memory. A release that runs well but has lost its network code feeds its watchdog happily. You see such cases only in your telemetry.

## See it in C++

`demos/swap_link.cpp` turns a sign 20,000 times in each of the two ways. A second thread plays a device that starts at a random moment and looks for the link:

```cpp
// Switches a symbolic link 20000 times, in two ways, while another thread keeps following it.
#include <stdlib.h>

#include <atomic>
#include <filesystem>
#include <functional>
#include <iostream>
#include <string>
#include <thread>

namespace fs = std::filesystem;

void try_it(const std::string& name, const fs::path& link,
            const std::function<void(const std::string&)>& point_to) {
  point_to("one");
  std::atomic<bool> done{false};
  long looks = 0, missing = 0;
  std::thread reader([&] {   // plays a device that starts at a random moment
    while (!done) {
      std::error_code error;
      const fs::path target = fs::read_symlink(link, error);
      ++looks;
      if (error) ++missing;
    }
  });
  for (int i = 0; i < 20000; ++i) point_to(i % 2 ? "one" : "two");
  done = true;
  reader.join();
  std::cout << name << ": looked " << looks << " times, link missing " << missing << " times\n";
}

int main() {
  char folder[] = "/tmp/swap_link_XXXXXX";
  if (::mkdtemp(folder) == nullptr) return 1;
  const fs::path link = fs::path(folder) / "current";
  const fs::path temporary = fs::path(folder) / ".current.tmp";

  try_it("delete, then create", link, [&](const std::string& target) {
    fs::remove(link);
    fs::create_symlink(target, link);
  });
  try_it("create, then rename", link, [&](const std::string& target) {
    fs::create_symlink(target, temporary);
    fs::rename(temporary, link);   // replaces the old link in one step
  });
  fs::remove_all(folder);
}
```

- `fs::read_symlink` reads the path in the link without following it. With an `std::error_code` it reports a missing link there and does not throw.
- `create_symlink(target, link)`: first what it says, then its name. The order is easy to mix up.
- `looks` and `missing` belong to the reader until `join()`. After that, `main` may read them (module 12).

## Run it

```text
pi@sentinel:~/course/code $ ./build/m21/swap_link
delete, then create: looked 220431 times, link missing 157517 times
create, then rename: looked 212126 times, link missing 0 times
```

Your numbers will differ, apart from the last zero. The loop does nothing but switch, so the gap looks huge. A real update hits it rarely. With a thousand devices and an update every month, "rarely" is a date in your calendar.

## Building for the Pi on another machine

So far you compiled on the Pi. That stays right for learning. For releases you want one machine that builds, tests and signs, and it is usually your laptop. Its processor speaks another language, so you need a **cross-compiler**: it runs on the laptop and writes programs for the Pi. On a Debian or Ubuntu laptop, or in WSL:

```text
$ sudo apt install g++-aarch64-linux-gnu
$ aarch64-linux-gnu-g++ -std=c++20 -O2 -s \
      m21-shipping/demos/swap_link.cpp -o swap_link
$ file swap_link
swap_link: ELF 64-bit LSB pie executable, ARM aarch64, …
$ ./swap_link
bash: ./swap_link: cannot execute binary file: Exec format error
```

The error is the proof that it worked: this file is not for the laptop. `-O2` optimises, and `-s` removes the information for the debugger. A release is much smaller without it, often by a factor of ten.

Two things go wrong in practice:

| Message | Cause | Cure |
|---|---|---|
| `version 'GLIBCXX_…' not found` on the Pi | the laptop's compiler is newer than the Pi's system library | build on the same Debian release that the Pi uses, for example in a virtual machine |
| `cannot find -lssl` while building | the laptop has OpenSSL only for its own processor | `sudo dpkg --add-architecture arm64`, `sudo apt update`, `sudo apt install libssl-dev:arm64` on Debian |

If that is too much for today, build your release on the Pi. The update does not care where a program was compiled. It cares who signed it.

> **On the bench:** Copy the cross-compiled `swap_link` to the Pi with `scp` and run it there. Four fast cores and a memory-backed `/tmp` give you quite different counts, and the same zero.

## Check yourself

1. The power fails after `.current.tmp` was created and before it was renamed. What does the device run, and what must the next update do?

<details><summary>Answer</summary>The old release: <code>current</code> was not touched. The next update finds a leftover <code>.current.tmp</code>, and has to remove it first, because creating a link fails if the name exists.</details>

2. Current is 1.1.0, previous is 1.0.0. Somebody activates 1.1.0 a second time. Why must `previous` not change?

<details><summary>Answer</summary>It would become 1.1.0, the current release. Then there is no way back to 1.0.0. Activating the current release has to do nothing.</details>

3. A new release prints an error and exits at once. After how many starts does our device return to the old one?

<details><summary>Answer</summary>After three. The fourth is refused by the start limit, the service now counts as failed, and the rollback unit acts.</details>

## Recap

- New beside old, then switch by renaming a link. At no moment is there no `current`.
- The order is: files onto the card, `previous`, `current`.
- systemd is the judge. Three failed starts, and the rollback unit turns the sign back.

You have all the parts. In the tutorial you turn a program into a service on your own Pi, freeze it with the button, and lock it in. In the lab you build the updater.
