# Lab: the device

## Goal

Milestones 2 to 8. After each one the device can do something new that you see on the breadboard, and it runs the whole time. At the end `sentinel` starts at boot, reports over TLS, survives outages, obeys your laptop and shows a page on your phone.

Plan about 40 minutes per milestone. This is more than one evening, and that is fine: every milestone ends in a working state.

## What you already have

- Milestone 1 from the tutorial, in `m22-capstone-build/lab/starter/`. `test_m1_boot` must be green before you begin.
- Your whole library in `netkit/include/nk/`.
- `field_node.cpp` from module 20. You may look things up there. Don't copy whole functions: some of them do two jobs that are now in two files.

| File | State |
|---|---|
| `sentinel.cpp`, `web_server.hpp`, `stamper.hpp`, `version.hpp`, `sentinel_topics.hpp`, `discovery.hpp`, `todo.hpp` | complete, leave them alone |
| `settings.hpp` | done in the tutorial |
| `outbox.hpp` | TODO 2a, 2b |
| `uplink.hpp` | TODO 3a, 3b, 8a; the constructor, `options`, `guarded` and the goodbye are given |
| `status_page.hpp` | TODO 6a, 6b; the HTML is given |
| `beacon.hpp` | TODO 7a, 7b; `join` is given |
| `device.hpp` | TODO 2c, 3c, 4a, 4b, 5a, 8b; `save`, `connect`, `pressed` and `snapshot` are given |

**The rhythm** is the same for every milestone: write, build, run the group, look at the breadboard, make a copy.

```text
$ cmake --build build/m22 -j2 --target lab_sentinel test_m2_outbox
$ ./build/m22/test_m2_outbox
$ ./build/m22/lab_sentinel ~/bench.conf
$ cp -r m22-capstone-build/lab/starter ~/m2-works
```

When you fill a TODO in, delete its call of `todo()`, and any `(void)…;` or harmless `return` beside it. The file `todo.hpp` and its `#include` lines may stay.

The tests bring their own broker, `tools/mini_broker.py`, so they need neither mosquitto nor a password. Without a breadboard, start the program with `NK_SIM=1`. Then `pkill -USR1 -x lab_sentinel` presses the button.

## Milestone 2: measure and keep

**Requirements**

1. `Outbox::next()` returns the oldest reading: the card (`card_`) before the memory (`memory_`). It returns `nullopt` if there is none, or while one is on its way. Asking twice gives the same answer.
2. `sent(id)` marks the oldest reading as on its way. `connection_lost()` takes the mark away; the reading stays.
3. `acknowledged(id)` removes the oldest reading and returns `true`, but only if `id` is the marked one. For any other id it changes nothing and returns `false`.
4. `save(online)` does not move anything if `online` is `true` and the card is empty. In all other cases it moves all readings from memory to the card, in order. It returns how many it moved.
5. If anything on the card has changed since the last `sync()`, also by `acknowledged`, `save` calls `sync()`. Otherwise it leaves the card alone.
6. If `append` throws, no reading is lost. If a full card drops the reading that is on its way, the mark goes too, and the late confirmation removes nothing. `card_.dropped()` grows by one in that case.
7. `measure()` puts each new reading into `last_` and through `stamper_` into the outbox, as `telemetry_json`. In simulation the clock counts as set (`bench_.simulated || clock_is_set()`). It ends with `send_next()`. If the sensor throws, `last_` is empty, and the log gets one line when the trouble begins and one when it ends.

**Test:** 4/7 after TODO 2a, 6/7 after 2b, 7/7 after 2c.

**On the bench:** Press the button: `button: temperature 21.4 C`. Hold the TMP102 between two fingers and press again. Every ten seconds a line says how many readings wait on the card. Kill the program with `pkill -KILL -x lab_sentinel` and start it again: "… readings from last time".

## Milestone 3: the uplink

**Requirements**

8. `connect()` takes the steps in this order: TCP, `secure`, CONNECT, subscribe to the command topic with QoS 1, publish `online` (QoS 1, retained). It waits for CONNACK before it subscribes, and for SUBACK before it says `online`. It does not wait for the PUBACK of `online`: that one arrives later through the loop, and because its id is not the id of a reading, the outbox ignores it. If any step fails, the exception goes to the caller, and `client_` stays empty.
9. TCP, TLS and CONNACK share `kAttemptLimit` (5 s). Each step gets what is left of it, but at least `kAtLeast` (1 s). `subscribe` has no limit of its own to set: it uses the one that you gave to `connect`.
10. Both handlers of the client are set before its `connect`. Afterwards the loop calls `process_readable` through `guarded`, and `tick_` fires every second. (Its handler is given. It calls `MqttClient::tick()`, which sends the pings of module 17.)
11. `fail(reason)` never destroys anything. It keeps the first reason and lets `report_loss_` fire on the next turn of the loop. The given handler does the rest.
12. In Backoff the device hangs up, tells the outbox, and tries again after `backoff_.next()`. The log says `next try in N ms`. The backoff starts from the beginning only if the device was online for at least `kStable` (30 s).

**Test:** 2/4 after 3a, 3/4 after 3b, 4/4 after 3c.

**On the bench:** Your broker wants a password, so type it once per SSH session:

```text
$ read -rs MQTT_PASSWORD; export MQTT_PASSWORD
$ ./build/m22/lab_sentinel ~/bench.conf
```

Green! Watch `mosquitto_sub -t 'sentinel/+/status' -v` in a second window. Then `sudo systemctl stop mosquitto`: red and yellow, with delays that grow. Start it again and wait for green.

## Milestone 4: readings travel

**Requirements**

13. `send_next()` publishes `outbox_->next()`, but only in the state Online, and tells the outbox the packet id. If `publish_reading` returns `nullopt`, nothing happens; the loss is reported by itself.
14. `acknowledged(id)` tells the outbox. If it was a reading, `delivered_` grows by one, and the next reading goes out.
15. So at most one reading is on its way, and an outage neither loses a reading nor changes the order.

**Test:** 1/5 after 4a, 5/5 after 4b.

**On the bench:** Stop the broker for two minutes. Start `mosquitto_sub -t 'sentinel/#' -v` in the moment after you start the broker again. How many readings arrive in the first second of green?

## Milestone 5: it obeys

**Requirements**

16. A message with the retain flag is refused. As in module 17, the broker sets that flag only when it hands out a message that it had stored before we subscribed. A command that arrives while we are online never has it, even if the sender stored it. It is obeyed now, and refused after the next reconnect.
17. `{"cmd":"report"}` measures at once. The log says `command: report`.
18. Everything else goes to `apply_command`. The log says `command: ` and its answer, for example `command: red on`.
19. Whatever is wrong with a command, the log says `command refused: ` and the reason. No LED changes, and the connection stays.

**Test:** 4/4.

**On the bench,** from any window (on your laptop with `-h`, `-p 8883`, `--cafile` and your user, as in module 17):

```text
$ mosquitto_pub -t sentinel/sentinel-01/command \
    -m '{"cmd":"led","led":"red","on":true}'
```

Then stop and start the broker. Why does red go off again at the end?

## Milestone 6: the page

**Requirements**

20. `to_json` returns one flat object with exactly these fields: `device`, `version`, `state`, `uptime_s`, `waiting`, `delivered`, `dropped`, `red`, `yellow`, `green`. If there is a last reading, one more: its metric as the name, and its value rounded to three decimals.
21. `/` answers with `to_html` and `text/html; charset=utf-8`, `/api/status` with `to_json` and `application/json`. Both ask `look_()` at that moment.
22. Any other target is 404, whatever the method. Another method than GET on the two known targets, also HEAD, is 405 with the header `Allow: GET`.

**Test:** 1/4 after 6a, 4/4 after 6b.

**On the bench:** Add `http_address = 0.0.0.0` to `~/bench.conf` and open `http://sentinel.local:8080/` on your phone. (If the phone does not know that name, use the Pi's IP address.) Stop the broker and watch "Waiting" grow.

## Milestone 7: easy to find

**Requirements**

23. A question gets one answer: its own id, the device id as name, and the port of the status page. Rubbish gets nothing. Network errors are ignored here.
24. `announce()` sends three copies with one random id to the group, port 7012, the first at once and the others 60 ms apart. No `sleep`: `copies_` does the waiting. If sending fails, one line in the log, and no more copies.

**Test:** 1/2 after 7a, 2/2 after 7b.

**On the bench:** `./build/m10/lab_finder find`, your program from module 10, prints the name and the address of your page. Start `lab_finder listen` and press the button.

## Milestone 8: locked and on duty

**Requirements**

25. With TLS, `secure` returns a `TlsStream` that checks the certificate against `settings_.broker`.
26. `report_ready()` sends `READY=1`. If `watchdog_interval()` returns a time, `watchdog_` fires with that interval. The handler that sends `WATCHDOG=1` is given.
27. `STOPPING=1` is the first thing in `say_goodbye()`.
28. SIGTERM ends the program with code 0, also in the middle of an attempt to connect, and all readings are on the card or at the broker.

**Test:** 5/6 after 8a, 6/6 after 8b.

**On the bench:** install it. The users, the unit and the updater are there since the lab of module 21, and `ca.pem` since module 17. Your password goes into `sentinel.env`, as one line `MQTT_PASSWORD=…`:

```text
$ cmake -S m22-capstone-build -B build/m22r -DCMAKE_BUILD_TYPE=Release
$ cmake --build build/m22r --target lab_sentinel
$ cd m22-capstone-build/units
$ sudo install -m 644 sentinel.conf /etc/sentinel/
$ sudo install -m 644 ~/mqtt-certs/ca.pem /etc/sentinel/
$ sudo install -m 600 /dev/null /etc/sentinel/sentinel.env
$ sudo nano /etc/sentinel/sentinel.env
$ sudo mkdir -p /etc/systemd/system/sentinel.service.d
$ sudo install -m 644 capstone.conf /etc/systemd/system/sentinel.service.d/
$ cd ../..
$ sudo -u sentinel-update mkdir /opt/sentinel/releases/2.0.0
$ sudo install -s -o sentinel-update -g sentinel-update -m 755 \
      build/m22r/lab_sentinel /opt/sentinel/releases/2.0.0/sentinel
$ sudo -u sentinel-update sentinel-updater activate /opt/sentinel 2.0.0
$ sudo systemctl daemon-reload
$ sudo systemctl enable --now sentinel
$ journalctl -u sentinel -f
```

Now reboot, and don't log in. Look at the breadboard. (Without one, add a line `Environment=NK_SIM=1` to the installed `capstone.conf` and look at the page.) Then walk through the acceptance table of lesson 5.

> **Safety:** The page and the discovery answers are for your home network. Do not forward port 8080 on your router, and set `http_address` back to `127.0.0.1` in networks that are not yours.

## Hints

<details><summary>2b: online, the card is empty, and one reading is on its way. Then the connection breaks. Is anything lost?</summary>
No. The reading is still in memory, and the next <code>save(false)</code> moves it to the card.
</details>

<details><summary>2b: which order inside the loop?</summary>
Append first, and only then <code>memory_.pop_front()</code>. If <code>append</code> throws, the reading is still in memory. Compare <code>card_.dropped()</code> before and after each single append.
</details>

<details><summary>3a: how do I share the time?</summary>
Calculate one deadline at the start. A small lambda <code>left()</code> returns <code>std::max(kAtLeast, std::chrono::ceil&lt;std::chrono::milliseconds&gt;(deadline - Clock::now()))</code>. Pass it to every step.
</details>

<details><summary>3a: when do I store the client in client_?</summary>
At the very end. Until then it is a local <code>unique_ptr</code>. If a step throws, it destroys itself, and <code>client_</code> was never touched.
</details>

<details><summary>3b: three lines are enough</summary>
Test <code>broken_</code> first, before the given <code>remove</code>. Then set <code>broken_</code> and <code>reason_</code>, and arm the timer with <code>std::chrono::milliseconds(0)</code>.
</details>

<details><summary>3c: how do I know how long we were online?</summary>
<code>came_online()</code> writes the time into <code>online_since_</code>. In <code>wait_for_retry()</code> it is empty if we have never been online since the last loss. Look at it, then <code>reset()</code> it.
</details>

<details><summary>4a: the first reading arrives, and then nothing more</summary>
Then nobody sends after an acknowledgement. That is TODO 4b.
</details>

<details><summary>5a: apply_command throws "unknown command report"</summary>
It comes from module 17 and knows only <code>led</code>. Look at <code>cmd</code> yourself first, with <code>parse_flat_json</code> and <code>find</code>.
</details>

<details><summary>7b: the timer never stops</summary>
<code>copies_left_</code> counts down in <code>send_copy()</code>. At zero: <code>copies_.disarm()</code>.
</details>

<details><summary>The service does not start</summary>
<code>journalctl -u sentinel -n 30</code>. "Permission denied" on a file: look at its owner and mode with <code>ls -l /etc/sentinel</code>. Only <code>sentinel.env</code> may be closed to the service.
</details>

<details><summary>The service blinks green, and there is no status page</summary>
That is the program from module 21. <code>sentinel-updater status /opt/sentinel</code> shows it: the rollback has acted. Either 2.0.0 went to Fault three times, or you started it four times within two minutes. Find the reason with <code>journalctl -u sentinel | grep -B2 BootFailed</code> and repair it. Then activate 2.0.0 again, <code>sudo systemctl reset-failed sentinel</code>, and <code>sudo systemctl restart sentinel</code>.
</details>

## Test it

```text
pi@sentinel:~/course/code $ ./check.sh 22
pi@sentinel:~/course/code $ SAN=1 ./check.sh 22
```

`check.sh` builds in a folder of its own, not in `build/m22`. All eight groups together take about two minutes, and the first build takes longer than that. You are done when you see `5/5`, `7/7`, `4/4`, `5/5`, `4/4`, `4/4`, `2/2` and `6/6`, in both runs. The tests use the simulated bench and free ports, so the installed service may keep running meanwhile.

## Stretch goals

- A press of the button in Backoff means "try now". Where does it belong, and what should happen to the backoff?
- If a reading is not confirmed within 30 seconds although the broker answers pings, give up the connection. Which part has to know that?
- Show `sent twice` on the page: how often was a reading sent again after a lost connection?
