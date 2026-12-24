# Lab: SNP, the decoder and the node

## Goal

Build `nk/framing.hpp`: an encoder and a streaming decoder for SNP frames, and a decoder for lines. Then write the node's side of the conversation. At the end your Pi streams temperatures and obeys LED commands, in a protocol that you can explain byte by byte.

## What you already have

- `nk/bytes.hpp` from module 04: `ByteWriter`, `ByteReader`, `ParseError`.
- The SNP specification in lesson 5. It is the authority. Keep it open.
- The shape of a streaming decoder from lesson 2 and the tutorial, and the order of decisions from lesson 4.
- The starter in `m09-framing/lab/starter/`:

| File | State |
|---|---|
| `include/nk/framing.hpp` | TODO 1 to 6 |
| `snp_session.hpp` | TODO 7; the payload helpers and `apply_command` are given |
| `snp_node.cpp` | complete: listens, reads the sensor, uses your decoder and session |
| `snp_hub.cpp` | complete: connects, sends commands, prints what comes back |

Everything compiles from the start. An unfinished TODO throws an exception with its number. When you fill one in, delete its `throw` and the `(void)…;` line.

## Requirements

**`encode_frame`**

1. Returns the 8 header bytes from the specification, followed by the payload. An empty payload is allowed.
2. A payload of 65536 bytes is allowed. A larger one throws `std::length_error`.

**`FrameDecoder`**

3. `feed` accepts any number of bytes, also none, and never throws because of their content.
4. `next` returns complete frames in order, one per call, then `std::nullopt`. The result does not depend on how the bytes were cut or glued.
5. With fewer than 8 waiting bytes, `next` returns `nullopt`, even if those bytes are already wrong.
6. As soon as 8 bytes are there, `next` throws `ParseError` for a wrong magic, a version other than 1, a type outside 1 to 7, or a length above 65536. It does not wait for the payload first.
7. After such an error, every further call of `next` throws `ParseError` again. Good frames in front of the bad header are still returned first.
8. If the header is fine but the payload is incomplete, `next` returns `nullopt` and loses nothing.

**`LineDecoder`**

9. `next` returns lines without their ending, `\n` or `\r\n`. Empty lines are returned as empty strings. Only one `\r` is removed, and only directly before the `\n`; any other `\r` belongs to the text.
10. A line longer than `max_line` throws `ParseError`, also if its end has not arrived yet. The ending does not count: a waiting `\r` at the very end may be half of one. Good lines in front are still returned first.

**`NodeSession::handle`**

11. Follows the conversation rules in the specification. The node's Hello carries the text `sentinel`, an Ack is empty, a Pong repeats the payload of the Ping, and the Error for an unknown command has the text `unknown command`.
12. Before Hello, any other type throws `ParseError`, switches no LED, and `ready()` stays false. After Hello, any type except Ping and Command throws `ParseError`.

The texts of your exceptions are not tested. Make them useful for you.

## Suggested path

1. **TODO 1, `encode_frame`.** Try it by hand against the example at the end of the specification. The tests need the encoder almost everywhere, so begin here. Expect 2/22 in `test_framing`.
2. **TODO 2, 3 and 4, `FrameDecoder`.** Write them together: no test can use `feed` without `next`. Expect 17/22.
3. **TODO 5 and 6, `LineDecoder`.** The same idea with text. Expect 22/22.
4. **TODO 7, `handle`.** Expect 6/6 in `test_session`.

## Hints

<details><summary>TODO 1: how do I write the type?</summary>
<code>static_cast&lt;std::uint8_t&gt;(frame.type)</code>. The length needs a cast as well, to <code>std::uint32_t</code>.
</details>

<details><summary>TODO 2: how do I erase from the front?</summary>
As in the tutorial, with <code>consumed_</code> instead of <code>reader.position()</code>. For a <code>std::string</code> it is shorter: <code>buffer_.erase(0, consumed_)</code>, and then <code>append(data.begin(), data.end())</code>.
</details>

<details><summary>TODO 3: which bytes do I look at?</summary>
Only at <code>waiting</code>. It begins at the first byte that has not been handed out. Create the <code>ByteReader</code> on <code>waiting</code> and not on <code>buffer_</code>.
</details>

<details><summary>TODO 4: how far must consumed_ move?</summary>
By everything the reader has read, header and payload. <code>reader.position()</code> knows it after you have called <code>reader.bytes(length)</code>. Use <code>+=</code>: there may be finished frames in front already.
</details>

<details><summary>TODO 4: how do I turn a view into a payload?</summary>
<code>Bytes(payload.begin(), payload.end())</code> makes a copy. The frame is then <code>Frame{static_cast&lt;MsgType&gt;(type), …}</code>.
</details>

<details><summary>TODO 6: one path or two?</summary>
One. <code>waiting.substr(0, newline)</code> also works if <code>newline</code> is <code>npos</code>: then it returns everything. So you can remove the <code>\r</code> and check the limit once, for finished and unfinished lines, and ask afterwards whether there was a <code>\n</code>.
</details>

<details><summary>TODO 7: how do I start?</summary>
With the state, as in the hub demo of lesson 5. Deal with "not ready" completely, including its <code>return</code>. Then use a <code>switch</code> over <code>frame.type</code> with two cases and a <code>default</code>.
</details>

<details><summary>TODO 7: how do I build the answers?</summary>
<code>return {nk::MsgType::Pong, frame.payload};</code> creates a <code>Frame</code>. <code>text_payload("…")</code> turns text into bytes, <code>nk::to_text</code> turns them back.
</details>

## Test it

```text
pi@sentinel:~/course/code $ ./check.sh 09
pi@sentinel:~/course/code $ SAN=1 ./check.sh 09
```

Do both. A forgotten `consumed_ = 0` can read outside the buffer, and the second command says so at once.

## On the bench

Your breadboard is the node's front panel. No `sudo` is needed. Build, and start the node:

```text
pi@sentinel:~/course/code $ cmake -S m09-framing -B build/m09
pi@sentinel:~/course/code $ cmake --build build/m09 -j2
pi@sentinel:~/course/code $ ./build/m09/lab_snp_node
```

In a second session, be the hub. Watch the LEDs, and stop it with Ctrl-C. They go dark:

```text
pi@sentinel:~/course/code $ ./build/m09/lab_snp_hub 127.0.0.1 7009 "red on" "purple on" "green on"
```

Now without any C++. `printf` writes the frames and `od` shows the answers in hex. Decode the first two by hand:

```text
$ (printf 'NK\x01\x01\x00\x00\x00\x02me'; sleep 1; printf 'NK\x01\x04\x00\x00\x00\x06red on'; sleep 2) | timeout 4 nc 127.0.0.1 7009 | od -A x -t x1z -v
```

Then send something hostile and read what the node says about it:

```text
$ printf 'NK\x01\x03\xff\xff\xff\xff' | timeout 3 nc 127.0.0.1 7009
```

To command the LEDs from your laptop, start the node with `./build/m09/lab_snp_node 0.0.0.0` and send the two `printf` frames to `sentinel.local`. SNP has no password, so do this in your own network only, and stop the node when you are done.

Without the breadboard, put `NK_SIM=1` in front of the node's command.

## Stretch goals

- Warm the TMP102 with a finger and watch the telemetry. Which bytes of the frame change?
- Write a hub in another language, using nothing but the specification. Note every question the page does not answer.
- Add a command `all off` to `apply_command`. Which lines of the specification have to change? Does the version?
