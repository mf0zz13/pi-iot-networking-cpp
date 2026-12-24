# Lab: an updater that trusts nobody but you

## Goal

Build the last three headers of `netkit`: `nk/log.hpp`, `nk/sd_notify.hpp` and `nk/ota.hpp`. With them, finish `updater`, a program that fetches a signed update, refuses everything that is forged, damaged or old, switches releases in one step, and goes back if the new one fails. At the end you update the service from the tutorial over the network, and then you break it on purpose.

## What you already have

- Lesson 1: log levels. Lesson 2: the notify protocol and the two kinds of socket address. Lesson 4: the order of an update. Lesson 5: turning the sign.
- Module 20: `fsync_directory()` from `nk/spool.hpp`. Module 15: `parse_flat_json()`. Module 02: `UniqueFd`, `throw_errno`.
- The starter in `m21-shipping/lab/starter`. It compiles, and nine TODOs are left. The declarations, the checks of version names, `UpdateManifest::parse`, `current_release`, and in `updater.hpp` everything apart from `install_update` are done. So is the command line in `updater.cpp`.

Read `updater.hpp` from the top before you start. Its given functions are the tools for TODO 9.

## Requirements

**`nk/log.hpp`**

1. `log(level, message)` writes one line to standard error, with **one** `write()` for the whole line. Levels less important than the limit are dropped. The limit is Info at the start.
2. If the environment variable `JOURNAL_STREAM` exists, the line starts with `<N>`, for example `<4>`. Otherwise it does not.
3. Every `\n` and every `\r` in the message becomes one space.

**`nk/sd_notify.hpp`**

4. `sd_notify(state)` sends `state` as one datagram to the socket in `NOTIFY_SOCKET` and returns true. It never throws. It returns false if the variable is missing, if nobody listens there, or if the path is shorter than 2 characters, does not fit into `sun_path` with a final zero, or starts with anything but `/` or `@`.
5. A path that starts with `/` is a file. `@name` is an abstract name: the `@` becomes a zero byte, and the length covers exactly the name.
6. `watchdog_interval()` returns half of `WATCHDOG_USEC` in milliseconds, and at least 1 ms. It returns `nullopt` if the variable is missing, not a number, or 0, or if `WATCHDOG_PID` exists and is not our own process number.

**`nk/ota.hpp`**

7. `sha256_hex(data)` returns 64 lower-case hexadecimal digits.
8. `verify_ed25519(key, data, signature)` returns true only for a correct signature. Wrong, damaged, empty and shortened signatures give false. (The exception for an unusable key is done.)
9. `detail::point_link(base, name, version)` makes `BASE/name` point to the relative path `releases/VERSION`. It creates `BASE/.NAME.tmp` and renames it, so `BASE/name` never disappears. A leftover `.NAME.tmp` is removed first.
10. `activate_release(base, version)` syncs the release, then sets `previous`, then `current`. If setting `previous` fails, it throws and `current` is unchanged. If VERSION is current already, nothing changes. The first activation creates no `previous`.
11. `rollback_release(base)` sets `current` to what `previous` names and returns true. `previous` stays as it is. It returns false and changes nothing if there is no `previous`, if it is current already, or if its folder is gone.

**`updater.hpp`**

12. `install_update` returns the new version on success.
13. A wrong signature, a version that is not higher than `highest_release()`, or a wrong hash throws `UpdateRefused`. Other failures, such as a download that throws, pass through. In all these cases the current release is unchanged.
14. The order: manifest and signature are downloaded, the signature is checked **before** the manifest is parsed, and an unwanted version is refused **before** the program is downloaded.
15. Versions are compared as numbers: 1.10.0 is higher than 1.9.0. The same version again is refused. A version that was rolled back is refused too. A version that is not three numbers gives a `ParseError`, also on a device without any release.
16. After activating, `remember_highest()` is called.

## Suggested path

Follow the numbers. `./check.sh 21` runs three test programs, and this is what each step brings:

| After | `test_log_notify` | `test_ota` | `test_updater` |
|---|---|---|---|
| TODO 1, `log` | 4/9 | 0/11 | 0/10 |
| TODO 2, `sd_notify` | 7/9 | 0/11 | 0/10 |
| TODO 3, `watchdog_interval` | 9/9 | 0/11 | 0/10 |
| TODO 4, `sha256_hex` | 9/9 | 1/11 | 0/10 |
| TODO 5, `verify_ed25519` | 9/9 | 3/11 | 0/10 |
| TODO 6, `point_link` | 9/9 | 3/11 | 0/10 |
| TODO 7, `activate_release` | 9/9 | 9/11 | 0/10 |
| TODO 8, `rollback_release` | 9/9 | 11/11 | 0/10 |
| TODO 9, `install_update` | 9/9 | 11/11 | 10/10 |

TODO 6 shows no progress of its own, because its first user is TODO 7.

## Hints

<details><summary>TODO 1: which comparison drops a message?</summary>
Smaller numbers are more important. Debug is 7 and the limit is 6, so the message goes if <code>level &gt; limit</code>. An <code>enum class</code> can be compared directly.
</details>

<details><summary>TODO 2: the file socket works, the abstract one doesn't</summary>
It is the length. For <code>@abc</code> the path has 4 characters, and the name in the kernel has 4 bytes too: a zero and <code>abc</code>. So the length is <code>offsetof(sockaddr_un, sun_path) + 4</code>, without a final zero.
</details>

<details><summary>TODO 3: from microseconds to half in milliseconds</summary>
Divide by 1000 for milliseconds and by 2 for the half: by 2000 in one step. For 500 that gives 0, and a timer of 0 ms would never fire. <code>std::max</code> repairs it.
</details>

<details><summary>TODO 4: a digit is missing now and then</summary>
The byte 0x0a needs two digits. With <code>std::snprintf</code>, the format is <code>%02x</code>, into an array of 3 chars.
</details>

<details><summary>TODO 7: what exactly is the order?</summary>
Ask for the current release and keep it in <code>old</code>. Return if it equals the version. Sync. Point <code>previous</code> at <code>old</code> if <code>old</code> is not empty. Point <code>current</code> at the version.
</details>

<details><summary>TODO 9: the skeleton</summary>
Two downloads, a check, a parse, a comparison, a download, a check, then <code>store_release</code>, <code>nk::activate_release</code>, <code>remember_highest</code>. Three of these steps end in <code>throw UpdateRefused(…)</code>.
</details>

<details><summary>TODO 9: the very first update fails with "a version looks like 1.2.3"</summary>
<code>highest_release()</code> is empty on a device without a release, and <code>parse_version("")</code> throws. Compare only if there is something to compare with.
</details>

## Test it

```text
pi@sentinel:~/course/code $ ./check.sh 21
pi@sentinel:~/course/code $ SAN=1 ./check.sh 21
```

The tests make their own keys in memory and use no network.

## On the bench

**Prepare the Pi.** `check.sh` builds in a folder of its own. So first build again in `build/m21`, the folder from lesson 1: the updater there still contains your old TODOs. Then copy `update-public.pem`, the public key from lesson 4, to the Pi's `/tmp` with `scp`, even if you did that before: `/tmp` is emptied at every reboot.

The updater gets a user of its own, who owns the releases. The service can still only read them:

```text
$ cd ~/course/code && cmake --build build/m21 -j2
$ sudo useradd --system --no-create-home \
       --shell /usr/sbin/nologin sentinel-update
$ sudo chown -R sentinel-update: /opt/sentinel
$ sudo install -m 755 build/m21/lab_updater /usr/local/bin/sentinel-updater
$ sudo cp m21-shipping/units/*.service /etc/systemd/system/
$ sudo mkdir -p /etc/sentinel
$ sudo install -m 644 /tmp/update-public.pem /etc/sentinel/
$ sudo nano /etc/sentinel/update.env
$ sudo systemctl daemon-reload
$ sudo systemctl restart sentinel
```

The unit files replace the one from the tutorial. If you work without a breadboard, add `Environment=NK_SIM=1` to `sentinel.service` again. `update.env` has one line, with your laptop's address: `MANIFEST_URL=http://192.168.1.20:8000/manifest.json`.

**Make a release** on the machine that has the key. Use a new folder, not the one with the keys, because you will publish everything in it. Copy the program `sentinel` from the Pi's `~/bench` there as `sentinel-1.1.0`. In `manifest.json`, put the version, the output of `sha256sum sentinel-1.1.0`, and the URL, on one line:

```text
{"version":"1.1.0","sha256":"19b0…","url":"http://192.168.1.20:8000/sentinel-1.1.0"}
```

```text
$ openssl pkeyutl -sign -rawin -inkey ~/sentinel-keys/update-key.pem \
      -in manifest.json -out manifest.json.sig
$ python3 -m http.server 8000
```

If the Pi cannot reach that server (WSL hides it from your network, and some firewalls do too), copy the release folder to the Pi, serve it there, and write `127.0.0.1` in both URLs before you sign. That is no loss of security: the trust is in the signature, not in the place.

**Update**, on the Pi, with `journalctl -f` in the second window:

```text
$ sudo systemctl start sentinel-update
$ sentinel-updater status /opt/sentinel
current 1.1.0, highest 1.1.0
```

Start the update again: it is refused, because 1.1.0 is not newer than 1.1.0. Change one digit in the manifest without signing: refused, for another reason.

**Now ship a disaster.** Make `sentinel-1.2.0` a script with the two lines `#!/bin/sh` and `exit 1`, with a correct manifest and signature. Update, keep your hands off, and watch the LEDs. They go dark for about six seconds, and then green blinks again. `status` says `current 1.1.0, highest 1.2.0`.

Stop the web server when you are done.

## Stretch goals

- Write the release steps as a shell script for your laptop: hash, manifest, signature. A person who types them by hand will forget one some day.
- Releases pile up. Add a command `clean` that deletes every release that is neither current nor previous.
- Give the manifest a key `product`, and refuse a manifest that is for another device. What could happen without it if you use one key for two products?
