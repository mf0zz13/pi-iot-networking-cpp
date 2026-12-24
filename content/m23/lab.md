# Lab: the bad network, and the acceptance

## Goal

You write `chaos_proxy`, a proxy that delays, chops, damages, stalls, cuts and refuses, exactly as you order. You write the `Ledger`, a judge that finds every missing reading. Then the device from module 22 has to pass between them. It ends with a signed update of the running device and a soak of 24 hours in which you pull the plug.

## What you already have

- From lesson 1: the five faces, and `SO_LINGER`. From lesson 2: one queue per direction, a time on every piece, one timer.
- From module 13: `nk::EventLoop` and `nk::Connection`. From module 14: `nk::TimerFd` and `tcp_connect_timeout`. From module 21: `nk::log`.
- The starter in `m23-capstone-prove/lab/starter/`:

| File | State |
|---|---|
| `chaos_proxy.hpp` | TODO 1 to 7; what is marked GIVEN is done |
| `ledger.hpp` | TODO 8 |
| `chaos_proxy.cpp`, `logbook.cpp` | complete: the programs around them |
| `sentinel.cpp`, `updater.cpp` | complete: they build the device and the updater |

This module builds alone, so it has a copy of the reference device in `m23-capstone-prove/device/`. **You may put your own device there.** The README in that folder says how, and that is the better test. The updater from module 21 is in `update/`, together with a new script, `make_release.sh`.

Read `chaos_proxy.hpp` from the top before you start, above all `struct Lane`, `connect_lane` and `deliver`. "Up" means from the client to the server, "down" the other way.

## Requirements

**Tools**

1. `damage(data, every, seen)` adds 1 to `seen` for each byte, and flips the lowest bit of the byte whenever `seen` is then a multiple of `every`. `seen` goes on across calls. With `every` = 0 nothing is damaged, but the bytes are still counted.
2. `pieces_of(data, most)` cuts data into pieces of `most` bytes; only the last may be shorter. `most` = 0 gives one piece with everything. No data gives no piece.

**Visitors**

3. `welcome()` accepts one visitor and connects to the real server within `kServerLimit`. The visitor gets the next number (`++last_number_`) and an entry in `visitors_`: `client` feeds the lane `up`, `server` feeds the lane `down`.
4. If the server cannot be reached, the visitor's connection is closed and the proxy goes on. No exception leaves `welcome()`. `EAGAIN` means that the visitor has gone already, and is not worth a line in the log.

**Lanes**

5. `arrived(lane, data)` damages, then cuts, then appends the pieces to `lane.waiting`, adds their sizes to `waiting_bytes`, and calls `wake()`. It sends nothing itself.
6. The time to leave is now + `delay`. With `chop`, each piece leaves at least `kChopGap` after the piece before it in the same lane, even if that one came earlier.
7. `advance(lane, from, to, now)` sends all pieces from the front whose time has come, and keeps `waiting_bytes` right. The order in a lane never changes, even if a later piece is due first. It returns the time of the next piece, or `nullopt` if the lane is empty.
8. If the lane is empty and `from` is no longer open, `to` ends politely with `close_after_flush()`. So the end always arrives after the data.

**Faults**

9. `reset(visitor)` ends both connections with a TCP reset, so both ends see `ECONNRESET`. A side that is closed already (`fd() < 0`) is left alone. `cut()`, which is given, uses it. What was waiting is lost.
10. `set(faults)` replaces all lasting faults. With `refuse`, the listening socket is taken out of the loop and closed, and `connect` fails with "Connection refused"; existing visitors stay. Without it, the door opens again on the same port. Both must be harmless if the door is closed or open already. It ends with `wake()`.
11. Given, but tested: during a stall, connections stay, new visitors are let in, and nothing is lost, not even an end. More than 1 MiB waiting in one lane costs that visitor the connection.

**The judge**

12. `Ledger::note(time_ms)` returns `Again` for a time that is still in `known_`, and counts it in `again_`.
13. Otherwise, a time below the newest one is `Late`: counted in `late_` and remembered, but not one of the `readings()`, and it changes neither the newest time nor the holes.
14. Otherwise it is `New`: counted, remembered, and now the newest. If two intervals or more have passed since the one before, the pair goes into `holes_`. The very first reading is always `New` and never makes a hole.

**Acceptance** (no code to write)

15. Behind your proxy and over TLS, the device comes online on a slow, chopped line. It survives a stall, a cut with a closed door, and damaged bytes. Every reading arrives, in order, with the right value.
16. An update that was damaged on the way is refused. The good one is installed while the device is in an outage, and no reading is lost.

## Suggested path

Follow the numbers. `./check.sh 23` runs five test programs:

| After | `test_proxy` | `test_accept_slow` | `test_accept_broken` | `test_update` | `test_ledger` |
|---|---|---|---|---|---|
| nothing | 1/14 | 0/2 | 0/2 | 0/1 | 0/5 |
| TODO 1, `damage` | 2/14 | 0/2 | 0/2 | 0/1 | 0/5 |
| TODO 2, `pieces_of` | 3/14 | 0/2 | 0/2 | 0/1 | 0/5 |
| TODO 3, `welcome` | 4/14 | 0/2 | 0/2 | 0/1 | 0/5 |
| TODO 4, `arrived` | 4/14 | 0/2 | 0/2 | 0/1 | 0/5 |
| TODO 5, `advance` | 11/14 | 2/2 | 1/2 | 0/1 | 0/5 |
| TODO 6, `reset` | 13/14 | 2/2 | 1/2 | 0/1 | 0/5 |
| TODO 7, `set` | 14/14 | 2/2 | 2/2 | 1/1 | 0/5 |
| TODO 8, `note` | 14/14 | 2/2 | 2/2 | 1/1 | 5/5 |

TODO 4 shows nothing by itself: the pieces are in the queue, and nobody lets them out before TODO 5.

## Hints

<details><summary>TODO 3: how do I make the two connections?</summary>
<code>connect_lane(std::move(client.fd), number, &amp;Visitor::up)</code> returns the <code>shared_ptr</code> for <code>client</code>. <code>&amp;Visitor::up</code> is a pointer to a member: it says "the lane <code>up</code> of whichever visitor it will be". The server gets <code>&amp;Visitor::down</code>.
</details>

<details><summary>TODO 3: which exceptions?</summary>
Two handlers. <code>std::system_error</code> first, because only there you can look at <code>problem.code().value()</code>. Then <code>std::exception</code>, for a server name that cannot be looked up.
</details>

<details><summary>TODO 4: the times with chop</summary>
Start with <code>leaves = now + delay</code>. If chop is on and somebody is waiting in the lane, take the larger of that and <code>waiting.back().leaves + kChopGap</code>. After each piece, add <code>kChopGap</code>.
</details>

<details><summary>TODO 5: the test says "fastslow "</summary>
You let a piece overtake. Look only at <code>front()</code>, in a <code>while</code>, and stop at the first piece that is not due.
</details>

<details><summary>TODO 5: the test says that "last words" never arrived</summary>
You passed the end on before the lane was empty. Return the time of the next piece first. Ask <code>from.open()</code> only after that.
</details>

<details><summary>TODO 6: the client sees a polite end</summary>
<code>close()</code> alone sends FIN. Before it: <code>const linger at_once{1, 0};</code> and <code>setsockopt</code> with <code>SOL_SOCKET</code> and <code>SO_LINGER</code>, as in <code>five_faces.cpp</code>.
</details>

<details><summary>TODO 7: which descriptor first?</summary>
<code>loop_.remove(door_.get())</code>, then <code>door_.reset()</code>. The other way round, the loop would be asked to forget descriptor -1. For opening, <code>open_door()</code> is given.
</details>

<details><summary>TODO 8: a repetition is reported as Late</summary>
The order of the questions. After an outage, old readings may come once more, and they are older than the newest one. Search <code>known_</code> first, with <code>std::find</code>.
</details>

## Test it

```text
pi@sentinel:~/course/code $ ./check.sh 23
pi@sentinel:~/course/code $ SAN=1 ./check.sh 23
```

The acceptance tests take most of the time, about 40 seconds together. They need no hardware and no network. To run one group alone, build and start it as in module 22:

```text
$ cmake --build build/m23 -j2 --target test_proxy
$ ./build/m23/test_proxy
```

## On the bench

### Part 1: an evening with the wicked manager

Put your proxy between the real device and its broker. In `/etc/sentinel/sentinel.conf`, set `port = 8884`. In one window start the proxy, in a second one follow the journal:

```text
$ ./build/m23/lab_chaos_proxy 8884 localhost 8883
$ sudo systemctl restart sentinel; journalctl -u sentinel -f
```

(If you have moved the device to a broker on the internet, go back to the one on the Pi for this evening. The certificate has to fit the name in the settings, and with the proxy in between that name is `localhost`.)

Now type orders into the first window and look at the **breadboard**. Fill this in, prediction first:

| Order | My prediction: LEDs, seconds | What happened |
|---|---|---|
| `delay 1000` | | |
| `chop 50` | | |
| `stall`, and `clear` after a minute | | |
| `cut` | | |
| `corrupt 500`, then `clear` | | |
| `refuse`, `cut`, and `clear` after five minutes | | |

Meanwhile press the button now and then. `dropped` on the status page must stay 0, and `waiting` must come back to 0.

### Part 2: a signed update of the running device

Module 22 installed version 2.0.0. The updater refuses everything that is not newer, so this is 2.1.0. Change something that you can see, for example a word in `to_html`, and build a small program:

```text
$ g++ -std=c++20 -O2 -s -I netkit/include \
      m23-capstone-prove/device/sentinel.cpp -o /tmp/sentinel \
      -lssl -lcrypto
```

`-O2 -s` is not optional here. Our `http_get` accepts at most 1 MiB, and the ordinary build has several. Copy `/tmp/sentinel` and `m23-capstone-prove/update/make_release.sh` to the machine that has the private key. There, with its own address in the URL:

```text
$ ./make_release.sh ~/sentinel-keys/update-key.pem 2.1.0 sentinel \
      http://192.168.1.20:8000 release
$ cd release && python3 -m http.server 8000
```

On the Pi, `sudo systemctl start sentinel-update`, as in module 21, with the page open on your phone. "Version" changes, "Waiting" returns to 0, "Dropped" stays 0. Try it a second time during a `refuse`.

### Part 3: 24 hours, with the plug pulled

Set the port back to 8883. Start the recorder from the tutorial. Start the logbook on a machine that keeps its power and runs Linux: your laptop, WSL, or the server from lesson 4. It needs the module's build, a copy of `ca.pem`, and a user that may read:

```text
$ export MQTT_USER=hub
$ read -rs MQTT_PASSWORD; export MQTT_PASSWORD
$ ./build/m23/lab_logbook sentinel.local 8883 sentinel-01 10 \
      readings.csv ca.pem
```

(With the rules from lesson 4 the user is `logbook`.) Then leave it alone, apart from this. "Line off" means: switch off the router if the broker is on the internet, or `sudo systemctl stop mosquitto` if it is on the Pi.

| Hour | You do | You should find |
|---|---|---|
| 0 | note PID, memory, descriptors | – |
| 1 | line off for ten minutes | spool grows, then 0; no hole |
| 3 | **pull the plug**, count to ten, plug in | one hole, about one boot long |
| 5 | line off; after five minutes pull the plug too; then switch everything on | one hole, up to 6 readings longer than in hour 3 |
| 24 | Ctrl-C at the logbook, `trend` over the record | see below |

Passed means: `dropped` is 0, no hole that you cannot explain, no `LATE`, memory and descriptors level, never above 80 °C, `vcgencmd get_throttled` shows `0x0`. Write the result under your table R1 to R12, with the date.

> **Safety:** Pull the plug at the wall or the supply, not the USB-C connector on the board. Keep a copy of your work somewhere else before hour 3.

> **Pi 4B limit:** After the plug the Pi does not know the time. Sentinel holds back its readings until the network has set the clock (module 20). So don't be surprised if green comes on and the first reading takes a moment longer.

## Stretch goals

- Add an order `half`: the lane `up` stalls, `down` goes on. The device then hears the broker, but not the other way round. What will it notice, and when?
- Let the proxy play a script from a file: `60 stall`, `80 clear`. Then you can give the same bad hour to two versions of your device and compare.
- `corrupt` without TLS finds a real weakness of the reference device. The walkthrough shows it. Try to find it first: `tls = false`, broker on this Pi, `corrupt 97`, and watch `waiting`.
