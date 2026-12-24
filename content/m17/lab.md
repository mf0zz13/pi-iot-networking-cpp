# Lab: nk/mqtt.hpp, a client that keeps its promises

## Goal

Build the heart of an MQTT client: the encoders, the streaming decoder, topic matching, receipts and keep-alive. A finished program, `mqtt_device`, then puts your client on the breadboard: it reports the temperature and obeys LED commands, over TLS.

## What you already have

- The packet tables in lesson 2, the receipt rules in lesson 3, the ping timing in lesson 4, the topic table in lesson 5.
- `ByteWriter` and `ByteReader` (module 04), the shape of a streaming decoder (module 09), `Stream` (module 16).
- `mqtt_tap` from the tutorial, to look at real packets.
- The starter, in `m17-mqtt/lab/starter`:

| File | State |
|---|---|
| `include/nk/mqtt.hpp` | TODO 1 to 8 |
| `sentinel_topics.hpp` | complete: the table from lesson 5 as code |
| `mqtt_device.cpp` | complete: event loop, reconnecting, LEDs, button |

The header is long, and most of it is given. Read `MqttClient` once from top to bottom before you start. You write the marked bodies only.

These helpers in `nk::detail` do the dull work. Use them:

| Helper | Does |
|---|---|
| `add_field(body, bytes)` | writes a 2-byte length and the content |
| `mqtt_packet(type, flags, body)` | puts the fixed header in front of a body, using your TODO 1 |

`as_bytes(text)` from module 04 turns a text into bytes for `add_field`. A `ByteWriter` lends you its bytes with `body.view()`. The view is valid until the next write, so ask for it last, as the argument of `mqtt_packet`.

`MqttClient` has a few given members that you call in TODO 7 and 8:

| Member | Does |
|---|---|
| `write(packet)` | sends a packet and stores the time in `last_sent_` |
| `readable(deadline)` | is there something to read? Waits until the deadline at most |
| `process_readable()` | reads what has arrived, without waiting, and calls `handle()` for each whole packet |
| `next_tick()` | the time at which `tick()` has something to do next |

`readable` first asks the stream's `has_pending()` and only then `poll()`. `process_readable` reads until `has_pending()` is false. You know the reason from module 16, lesson 5: TLS may hold bytes that `poll()` cannot see.

The checks of topics, filters, QoS and ids in front of the TODOs are given, too.

## Requirements

**Encoders**

1. `encode_remaining_length(n)` returns 1 to 4 bytes, as in lesson 2. 0 gives the single byte `00`. 321 gives `c1 02`.
2. `encode_connect` writes the fields in the order of the table in lesson 2. The clean-session flag follows `options.clean_session`. The will's QoS and retain flags follow `options.will`. An empty user name or password means: no flag and no field.
3. `encode_publish` writes the packet id only for QoS 1. For QoS 0 it ignores the id. The payload has no length in front.
4. `encode_subscribe` uses the packet flags `2`.

**Decoder**

5. `next()` returns whole packets in order, one per call, then `nullopt`. The result does not depend on how the bytes were cut or glued.
6. If the length or the body has not arrived completely, `next()` returns `nullopt` and loses nothing.
7. `next()` throws `ParseError` if the 4th length byte says "more follows", if the length is above `detail::kMaxMqttIncoming` (1 MiB; exactly 1 MiB is allowed), and if `check_header()` objects. All three happen **before** the body has arrived.

**Topics**

8. `topic_matches` follows lesson 1. `a/#` matches `a`. An empty level is a level: `a/+` matches `a/`, and `+` does not match `/a`. A filter that starts with a wildcard does not match a topic that starts with `$`. (This rule, and the check for invalid filters, are given.)

**Client**

9. Every PUBLISH from the broker goes to the `on_message` handler, if there is one. With QoS 1, a PUBACK with the same id follows after the handler has returned, also if no handler is set. No PUBACK if the handler threw, or if it called `disconnect()`.
10. A PUBACK removes its id from `unacked_` and calls the `on_ack` handler, if there is one. A PUBACK for an id that is not in `unacked_` is ignored, without a call.
11. `tick()` sends one PINGREQ when half the keep-alive time has passed since the last packet sent or since the last one received, whichever is longer ago. `next_tick()`, which is given, works this out. While the answer is missing, `tick()` sends no second ping.
12. If the answer is still missing after the other half, `tick()` first reads everything that has already arrived. If the PINGRESP is not among it, `tick()` throws `std::runtime_error`.

## Suggested path

There are three test programs: `test_codec` (bytes only), `test_client` (you against a scripted broker) and `test_device` (everything). The counts are what you should reach after each step.

| Step | TODO | `test_codec` | `test_client` | `test_device` |
|---|---|---|---|---|
| 1 | 1, `encode_remaining_length` | 2/15 | 0/13 | 0/4 |
| 2 | 2, `encode_connect` | 4/15 | 0/13 | 0/4 |
| 3 | 3 and 4, PUBLISH and SUBSCRIBE | 8/15 | 0/13 | 0/4 |
| 4 | 5, the decoder | 12/15 | 2/13 | 0/4 |
| 5 | 6, `topic_matches` | 15/15 | 2/13 | 0/4 |
| 6 | 7, messages and receipts | 15/15 | 9/13 | 4/4 |
| 7 | 8, `tick` | 15/15 | 13/13 | 4/4 |

Delete the `throw` and the `(void)` lines beside a TODO when you fill it in.

After step 6 the device already works. It sends a reading every 5 seconds and gets a receipt, and that is enough traffic to need no ping. TODO 8 shows its worth when the broker freezes.

## Hints

<details><summary>TODO 1: which kind of loop?</summary>
One that runs at least once, or the length 0 produces no byte at all. A <code>do … while</code> fits.
</details>

<details><summary>TODO 1: what happens in each round?</summary>
<code>length % 128</code> is the byte, <code>length /= 128</code> is what remains. If something remains, set the top bit with <code>|= 0x80</code> before you store the byte.
</details>

<details><summary>TODO 2: the order</summary>
Collect all flags first, because the flags byte is written before the fields that it announces. Then write: name, 4, flags, keep-alive, client id, will topic, will payload, user name, password. <code>keep_alive.count()</code> needs a cast to <code>std::uint16_t</code>.
</details>

<details><summary>TODO 2: a test says "wrong from byte 9"</summary>
Byte 9 is the flags byte. Write yours and the expected one in binary and look up the bit that differs in the drawing in lesson 2.
</details>

<details><summary>TODO 5: reading the length</summary>
Keep a shift that grows by 7: 0, 7, 14, 21. Before each byte, ask two questions in this order. Would this be the fifth byte? Then throw. Is there a byte at all? If not, return <code>nullopt</code>. Convert the 7 bits to <code>std::size_t</code> before you shift them.
</details>

<details><summary>TODO 5: how far does position_ move?</summary>
By everything <code>in</code> has read, header included. <code>in</code> looks at the rest of the buffer, from <code>position_</code> on, and <code>in.position()</code> counts from there. So add it to the old value: <code>position_ += in.position()</code>. Move it only when the whole packet is there. As long as you return <code>nullopt</code>, the next call must begin at the same first byte again.
</details>

<details><summary>TODO 6: cutting off one level</summary>
<code>std::min(filter.find('/'), filter.size())</code> gives the end of the first level, also if there is no <code>/</code>. <code>remove_prefix</code> drops the level and its slash from a <code>string_view</code>.
</details>

<details><summary>TODO 6: when may I say yes?</summary>
At a <code>#</code>, or when both sides end in the same round. If only the topic has ended, one case is still a match: what is left of the filter is exactly <code>#</code>.
</details>

<details><summary>TODO 7: calling a handler that may not exist</summary>
<code>if (const Handler handler = on_message_) handler(message);</code> makes a copy, tests whether it holds a function, and calls it. For the receipt, <code>encode_puback(id)</code> is given, and so is <code>write(…)</code>.
</details>

<details><summary>TODO 7: how do I know that the id was there?</summary>
<code>erase</code> of a <code>std::set</code> returns how many elements it removed: 0 or 1.
</details>

<details><summary>TODO 8: two pings, or a broker that is never given up</summary>
Did you set <code>ping_sent_</code> after sending? <code>next_tick()</code> looks at it to find out what comes next. It is cleared in <code>handle()</code> when the PINGRESP arrives.
</details>

## Test it

```text
pi@sentinel:~/course/code $ ./check.sh 17
pi@sentinel:~/course/code $ SAN=1 ./check.sh 17
```

The tests start their own small broker, so your mosquitto is not involved. The names of the tests say which TODO they check.

## On the bench

The broker must run with the configuration from lesson 5. Build, and give the device its password through the environment. An argument would be visible to every user of the Pi. `read -s` asks without showing what you type, and `export` hands the variable to the programs you start:

```text
pi@sentinel:~/course/code $ cmake -S m17-mqtt -B build/m17
pi@sentinel:~/course/code $ cmake --build build/m17 -j2
pi@sentinel:~/course/code $ read -rs MQTT_PASSWORD; export MQTT_PASSWORD
pi@sentinel:~/course/code $ ./build/m17/lab_mqtt_device localhost 8883 \
    sentinel-01 ~/mqtt-certs/ca.pem
```

In a second window, watch with `mosquitto_sub -t 'sentinel/#' -v`. In a third, give orders:

```text
$ mosquitto_pub -t sentinel/sentinel-01/command -q 1 \
    -m '{"cmd":"led","led":"red","on":true}'
```

The red LED lights up. Press the button: the device reports at once. Then try these, and watch the status topic each time:

1. Stop the device with Ctrl-C. Which `offline` is this, the will or the device's own?
2. Start it again and kill it from another window with `pkill -KILL -f lab_mqtt_device`. Which one now?
3. Restart the broker with `sudo systemctl restart mosquitto`. The yellow LED comes on, and the device returns by itself.
4. Let it connect through the tap: `mqtt_tap` in one window, and the device with `localhost 1884 sentinel-01`, without the CA file.
5. Freeze the broker with `sudo pkill -STOP -x mosquitto`. TCP stays connected. How long until the device gives up? Wake the broker with `-CONT` instead of `-STOP`.

Without the breadboard, put `NK_SIM=1` in front of the device's command.

## Stretch goals

- Write `fleet_watch`: subscribe to `sentinel/+/status` and light green if every known device is online, red otherwise. `poll()` is enough, you need no event loop.
- Add a command `{"cmd":"report"}` that sends a reading at once. Which rules of the table do you have to check?
