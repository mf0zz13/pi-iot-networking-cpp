# Lab: settings, a state machine and a spool

## Goal

Finish three headers: `nk/config.hpp`, `nk/state_machine.hpp` and `nk/spool.hpp`. They turn the given program `field_node` into a device that keeps its readings when the broker is away, when it is killed, and when both happen at once.

Plan about 75 minutes. The spool is the largest part.

## What you already have

Everything is in `~/course/code/m20-device-architecture/lab/starter/`.

| File | Given | Yours |
|---|---|---|
| `include/nk/config.hpp` | `load`, `get`, `require`, `get_or`, `get_bool`, `trim`, `without_comment` | TODO 1, 2 |
| `include/nk/state_machine.hpp` | the enums, both `to_string` | TODO 3, 4 |
| `include/nk/spool.hpp` | `crc32`, `encode`, `fsync_directory`, `write_all`, `write_to_file`, `read_file`, the constructor | TODO 5 to 9 |
| `field_node.cpp` | everything | nothing |

A `Spool` keeps its waiting records in memory (`records_`, a `std::deque`, oldest first) **and** in the file. The file may hold more than the memory, because a record that is finished stays in the file for a while:

```text
file:      [ finished | finished | waiting | waiting ]
             popped or dropped     = records_ (size 2)
             records_in_file_ = 4
```

## Requirements

**config.hpp** (the format is in lesson 1)

1. `Config::parse(text)` accepts the format from lesson 1. The last line may lack its newline. An empty value is allowed. Lines are counted from 1, including empty ones. Mistakes throw `ParseError` with exactly these texts:
   - `config line 2: expected key = value`
   - `config line 3: nothing in front of the =`
   - `config line 3: 'port' is already set above`
2. `get_int(key, def)` returns `def` only if the key is absent. The whole value must be a number that fits into a `long`. Otherwise: `ParseError` with `config: 'port' should be a whole number, not '60s'`.

**state_machine.hpp**

3. `next_state` follows this table. `StopRequested` leads to `Stopping` from everywhere. Every pair that is not listed leaves the state as it is.

| State | Event → new state |
|---|---|
| `Booting` | `BootOk` → `Connecting`, `BootFailed` → `Fault` |
| `Connecting` | `Connected` → `Online`, `ConnectFailed` → `Backoff`, `ConnectionLost` → `Backoff` |
| `Online` | `ConnectionLost` → `Backoff` |
| `Backoff` | `RetryTimer` → `Connecting` |

4. `leds_for`: Booting all three, Connecting yellow, Online green, Backoff red and yellow, Fault red, Stopping none.

**spool.hpp**

5. `load()` reads the file at the start and returns `true` if anything was damaged.
   - A torn header, or a length that is 0, above 65,536 or longer than the rest: stop there.
   - A good length but a wrong CRC: skip this record and go on.
   - More than `max_records` good ones: keep the newest. They do not count as dropped.
   - `file_size_` is the size of the file, `records_in_file_` the number of good records in it.
6. `append(record)` refuses records of 0 or more than 65,536 bytes with `std::invalid_argument`. If the spool is full, the oldest record goes and `dropped()` rises by one. If writing fails, nothing has changed.
7. `pop_front()` on an empty spool does nothing. While other records are waiting, the file stays untouched. With the last one, the file is cut to 0 bytes.
8. `compact()` writes the waiting records to `<path>.tmp` and puts that in the place of the old file, with the four steps from lesson 3. Later appends must go to the new file.
9. `sync()`: afterwards, a power cut loses no record that was appended, and brings back none that was popped. It calls `compact()` only if popped records would come back at a restart. Otherwise one `fsync` of the file is enough.

## Suggested path

Follow the numbers. Delete the `throw` when you start on a TODO. Run `./check.sh 20` after each one. Passing checks per test program:

| After TODO | config | state_machine | spool | field_node |
|---|---|---|---|---|
| (start) | 0/5 | 1/4 | 0/15 | 0/2 |
| 1 | 4/5 | 1/4 | 0/15 | 0/2 |
| 2 | 5/5 | 1/4 | 0/15 | 0/2 |
| 3 | 5/5 | 3/4 | 0/15 | 1/2 |
| 4 | 5/5 | 4/4 | 0/15 | 1/2 |
| 5 | 5/5 | 4/4 | 2/15 | 1/2 |
| 6 | 5/5 | 4/4 | 6/15 | 1/2 |
| 7 | 5/5 | 4/4 | 7/15 | 1/2 |
| 8 | 5/5 | 4/4 | 12/15 | 1/2 |
| 9 | 5/5 | 4/4 | 15/15 | 2/2 |

Until TODO 9 is done, `field_node` waits in vain, and `check.sh` can take up to a minute. After TODO 4 is a good place for a break.

## Hints

<details><summary>TODO 1: walking through the lines</summary>
Look for <code>'\n'</code> with <code>text.find</code>. The line is <code>text.substr(0, newline)</code>. That also works if nothing was found. Then make <code>text</code> shorter: empty if there was no newline, otherwise <code>text.substr(newline + 1)</code>.
</details>

<details><summary>TODO 1: noticing a duplicate</summary>
<code>values_.emplace(key, value)</code> changes nothing if the key is there already, and tells you so: <code>.second</code> of its result is then <code>false</code>.
</details>

<details><summary>TODO 2: "60s" becomes 60</summary>
<code>std::from_chars</code> stops at the first character that does not fit, and is content. Compare the pointer it returns (<code>.ptr</code>) with the end of the text.
</details>

<details><summary>TODO 5: which checks come first?</summary>
Those from <code>read_back</code> in lesson 4, in the same order. New are the upper limit, the return value, and that a wrong CRC does not end the loop: remember it in a <code>bool</code>, then <code>continue</code>.
</details>

<details><summary>TODO 6: how can "nothing has changed" work?</summary>
Do everything that can fail first. If <code>write_to_file</code> throws, the lines behind it do not run. So count and <code>emplace_back</code> only after it.
</details>

<details><summary>TODO 8: appends disappear after a compaction</summary>
A descriptor belongs to a file, not to a name. After the rename, <code>fd_</code> still points at the old file, which has no name any more. Replace it: <code>fd_ = std::move(fresh);</code>.
</details>

<details><summary>TODO 9: when would popped records come back?</summary>
Ask what <code>load()</code> would find now: every record in the file, but at most <code>max_records_</code>. Compare <code>std::min(records_in_file_, max_records_)</code> with <code>records_.size()</code>.
</details>

## Test it

```text
pi@sentinel:~/course/code $ ./check.sh 20
pi@sentinel:~/course/code $ SAN=1 ./check.sh 20
```

One test starts a writer and kills it, fifteen times. Another one cuts a file at every single byte. No test can pull the plug, so the tests watch which `fsync` and `rename` calls you make, and in which order.

## On the bench

Use the broker from module 17, with the password for `sentinel-01`. Create `~/field_node.conf` with your own paths. Write them out in full: only the shell understands `~`.

```conf
device_id    = sentinel-01
broker       = localhost
port         = 8883
ca_file      = /home/pi/mqtt-certs/ca.pem
spool_file   = /home/pi/field_node.spool
interval_s   = 5
save_every_s = 60
spool_max    = 8640       # half a day at one reading every 5 seconds
```

```text
pi@sentinel:~/course/code $ cmake -S m20-device-architecture -B build/m20
pi@sentinel:~/course/code $ cmake --build build/m20 -j2
pi@sentinel:~/course/code $ read -rs MQTT_PASSWORD; export MQTT_PASSWORD
pi@sentinel:~/course/code $ ./build/m20/lab_field_node ~/field_node.conf
```

All three LEDs light up for a second, then yellow, then green. In a second window, watch with `mosquitto_sub -t 'sentinel/#' -v`. Now take the broker away: `sudo systemctl stop mosquitto`. Red and yellow. Wait three minutes, and in the meantime kill the device with `pkill -KILL -x lab_field_node` right after a line that begins with `saved`. Start it again, and then the broker. This is a shortened run from a PC, with one reading per second and without the kill:

```text
sentinel-01: 0 readings from last time
Booting --BootOk--> Connecting
Connecting --Connected--> Online
MQTT: broker closed the connection
Online --ConnectionLost--> Backoff
next try in 865 ms
…
saved 5, waiting on the card: 17, dropped: 0
saved 5, waiting on the card: 22, dropped: 0
Backoff --RetryTimer--> Connecting
Connecting --Connected--> Online
caught up: 22 readings from the card
```

Look at the `time_ms` values in the other window: one every five seconds, with one gap for the time when the program was dead.

If your broker runs on another machine, pull the network cable instead, or switch off the router. Then try a mistake: write `port = 88e3`. Red, and a message that names the problem.

Without the breadboard, put `NK_SIM=1` in front of the command.

## Stretch goals

- Run the device through `strace -f -e trace=write,fsync,rename,ftruncate`. How often does it touch the spool file in five minutes online, and in five minutes offline?
- Add a setting `max_age_h`, and skip readings from the spool that are older than that when the network returns. Which clock do you need, and when can you not trust it?
