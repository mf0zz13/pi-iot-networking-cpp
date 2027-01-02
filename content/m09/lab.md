# Lab: SNP, the decoder and the node

## Goal

Write `nk/framing.hpp`: an encoder and a streaming decoder for SNP frames, and a decoder for lines. Then write the node's side of the conversation. At the end your Pi sends temperatures and obeys commands for its LEDs, in a protocol that you can explain byte by byte. The tests need no breadboard.

## What you already have

- `ByteWriter`, `ByteReader` and `ParseError` from module 04, and `send_all` and `recv_some` from module 07.
- **The specification in lesson 13.** It is your contract. Keep it open beside your editor.
- The programs of the lessons and of the tutorial. The table below says which one belongs to which TODO.
- The starter, in `m09-framing/lab/starter`:

| File | Your part | Given |
|---|---|---|
| `include/nk/framing.hpp` | TODO 1 to 6 | the constants, `MsgType`, `Frame`, the members of both decoders |
| `snp_session.hpp` | TODO 7 | the payload helpers, `apply_command` |
| `snp_node.cpp` | TODO 8 | the loop around it with its clocks, `main` |
| `snp_hub.cpp`, `port.hpp` | – | everything |

Everything compiles from the start. An unfinished TODO throws an exception with its number. When you fill one in, delete its `throw`, and the `(void)` lines beside it.

All commands start in `~/course/code`, so type `cd ~/course/code` first in each new SSH window. Please leave `netkit/include/nk/framing.hpp` closed until you are finished. It is the solution.

## Requirements

**`encode_frame(frame)`**

1. It returns the eight header bytes of the specification, and then the payload. An empty payload is allowed.
2. A payload of 65536 bytes is allowed. A larger one throws `std::length_error`.

**`FrameDecoder`**

3. `feed` takes any number of bytes, also none. It never throws because of what they say.
4. `next` returns the complete frames in their order, one with each call, and then `std::nullopt`. How the bytes were cut or glued makes no difference.
5. With fewer than 8 bytes waiting, `next` returns `nullopt`, even if these bytes are wrong already.
6. As soon as 8 bytes are waiting, `next` throws `ParseError` for a wrong magic, a version other than 1, a type outside 1 to 7, or a length above 65536. It doesn't wait for the payload first.
7. After such an error every further call of `next` throws `ParseError` again. Good frames in front of the bad header are returned first.
8. If the header is good and the payload isn't complete, `next` returns `nullopt`, and nothing is lost.
9. Frames that were handed out don't stay in memory. The next `feed` removes them.

**`LineDecoder`**

10. `next` returns lines without their end, `\n` or `\r\n`. Empty lines come as empty strings. Only one `\r` is taken away, and only directly in front of the `\n`. Every other `\r` belongs to the text.
11. A line with more than `max_line` bytes throws `ParseError`, also if its end hasn't arrived yet, and again with every further call. The end doesn't count. (Bytes, and not letters: `é` has two.) A `\r` that is the last byte waiting may be half an end, so it doesn't count either. Good lines in front are returned first.
12. For `feed` and for the memory the same holds as in 3 and 9.

**`NodeSession::handle(frame)`**

13. Before the Hello, a Hello is answered with a Hello that carries the text `sentinel`, and from then on `ready()` is true. The name in the hub's Hello isn't checked. It may be empty, or no proper text. Any other type throws `ParseError`, switches no LED, and `ready()` stays false.
14. After the Hello: a Ping is answered with a Pong that has the same payload. A Command goes to `apply_command`. If that returns true, the answer is an Ack with an empty payload, and otherwise an Error with the text `unknown command`. Every other type, also a second Hello, throws `ParseError`.

**`receive_and_answer(hub, decoder, session)`**

15. It calls `recv_some` **once**. The size of your buffer is up to you. What arrives may be less than the hub has sent, whatever the size. If the hub has hung up, it returns false, also in the middle of a frame.
16. Otherwise it gives the decoder what has arrived, sends one answer for each frame that is complete now, in their order, and returns true. If nothing is complete yet, it returns true as well.
17. It catches no exception. Answers to good frames in front of a mistake have been sent by then.

The texts of your exceptions are not tested. Write them so that they help you.

## Suggested path

Run `./check.sh 09` after each step. There are three test programs:

| After | Function | Look at | `test_framing` | `test_session` | `test_snp_node` |
|---|---|---|---|---|---|
| the start | – | – | 0/24 | 0/6 | 0/8 |
| TODO 1 | `encode_frame` | lessons 6 and 8 | 2/24 | 0/6 | 0/8 |
| TODO 2, 3, 4 | `FrameDecoder` | lessons 9 and 11 | 18/24 | 0/6 | 0/8 |
| TODO 5, 6 | `LineDecoder` | lessons 2, 3 and 4 | 24/24 | 0/6 | 0/8 |
| TODO 7 | `handle` | lessons 12 and 13 | 24/24 | 6/6 | 0/8 |
| TODO 8 | `receive_and_answer` | lesson 2, and step 6 of the tutorial | 24/24 | 6/6 | 8/8 |

The other tests need `encode_frame` nearly everywhere, so begin with it. Write TODO 2, 3 and 4 together: no test can use `feed` without `next`.

If `check.sh` ends with `BUILD FAILED`, no test has run yet. Read the first error: it names a file and a line.

## Hints

<details><summary>TODO 1: how do I write the type?</summary>
<code>static_cast&lt;std::uint8_t&gt;(frame.type)</code>. The length needs a cast as well, to <code>std::uint32_t</code>. <code>make_header</code> in <code>who_is_calling.cpp</code> does the same.
</details>

<details><summary>TODO 2: how do I erase at the front?</summary>
As in the tutorial, but with <code>consumed_</code> in place of <code>reader.position()</code>. For a <code>std::string</code> it is shorter: <code>buffer_.erase(0, consumed_)</code>, and then <code>append(data.begin(), data.end())</code>.
</details>

<details><summary>TODO 3: which bytes do I look at?</summary>
Only at <code>waiting</code>. It begins with the first byte that hasn't been handed out. So make the <code>ByteReader</code> from <code>waiting</code>, and not from <code>buffer_</code>.
</details>

<details><summary>TODO 3: in which order?</summary>
The picture in lesson 9, from top to bottom. The check of the length belongs to the header, so it comes before the question whether the payload is here.
</details>

<details><summary>TODO 4: how far does consumed_ move?</summary>
By everything that the reader has read, header and payload. After <code>reader.bytes(length)</code>, that is <code>reader.position()</code>. Use <code>+=</code>, because finished frames may lie in front already.
</details>

<details><summary>TODO 4: how do I make a payload from a view?</summary>
<code>Bytes(payload.begin(), payload.end())</code> makes a copy. The frame is then <code>Frame{static_cast&lt;MsgType&gt;(type), …}</code>.
</details>

<details><summary>TODO 6: one way or two?</summary>
One. If <code>newline</code> is <code>npos</code>, <code>waiting.substr(0, newline)</code> returns everything. So you can take away the <code>\r</code> and check the limit once, for finished and unfinished lines. Only then ask whether there was a <code>\n</code>.
</details>

<details><summary>TODO 7: how do I begin?</summary>
With the state, as <code>received</code> in <code>hub_conversation.cpp</code> does. Deal completely with "not ready", including the <code>return</code>. Then a <code>switch</code> over <code>frame.type</code>, with two cases and a <code>default</code>.
</details>

<details><summary>TODO 7: how do I build the answers?</summary>
<code>return {nk::MsgType::Pong, frame.payload};</code> makes a <code>Frame</code>. <code>text_payload("…")</code> turns text into bytes, and <code>nk::to_text</code> turns bytes into text.
</details>

<details><summary>TODO 8: "should be Ack, got (no answer)"</summary>
You take one frame from the decoder and return. The second one stays on the table until the hub sends something again (lesson 2).
</details>

<details><summary>TODO 8: "receive_and_answer() does not return"</summary>
There is a loop around your <code>recv_some</code>. That loop is in <code>serve</code> already. Between two receives it looks at the clock, because the next reading may be due.
</details>

## Test it

```text
pi@sentinel:~/course/code $ ./check.sh 09
pi@sentinel:~/course/code $ SAN=1 ./check.sh 09
```

Do both. A forgotten `consumed_ = 0` can read outside the buffer, and the second command, with the memory checkers from module 01, names the line. It takes about a minute.

`test_snp_node` needs five seconds even when all is well. Its last test sends a Hello so slowly that the node has to lose its patience.

The lab is finished when both commands end with `24/24 passed`, `6/6 passed` and `8/8 passed`.

## On the bench

`check.sh` builds in a folder of its own. So bring `build/m09` up to date, and start the node with the real LEDs, in window A:

```text
pi@sentinel:~/course/code $ cmake --build build/m09 -j2
pi@sentinel:~/course/code $ ./build/m09/lab_snp_node
```

You need no `sudo`, as in the tutorial. If it says `Device or resource busy`, another program still holds the pins, perhaps `blink_node`. If it says `No TMP102 (…): using the CPU temperature instead`, the readings come from the processor. **No breadboard?** Put `NK_SIM=1` in front of the node. Then window A shows lines such as `[red] ON`.

**1. Be the hub.** In window B, a second SSH window, and watch the LEDs. (Recorded with simulated LEDs and a simulated sensor.)

```text
pi@sentinel:~/course/code $ ./build/m09/lab_snp_hub 127.0.0.1 7009 "red on" "purple on" "green on"
Hello from sentinel
> red on
Telemetry temperature 21.000 C at 1798647027273
Ack
> purple on
Error: unknown command
> green on
Ack
Telemetry temperature 21.209 C at 1798647029276
Telemetry temperature 21.416 C at 1798647031283
^C
```

Where did the answer to `red on` come, and what came in between? After Ctrl-C both LEDs go dark: rule 6.

**2. Be the hub by hand.** Again in window B, now without any C++. `printf` writes the bytes: `\x02` is the byte 0x02, and letters stand for themselves. Each frame gets a name here, as a small function of the shell. The `sleep`s keep the connection open for a moment. `timeout 4` ends `nc` after four seconds, and only then does `od` have everything:

```text
pi@sentinel:~/course/code $ hello() { printf 'NK\x01\x01\x00\x00\x00\x02me'; }
pi@sentinel:~/course/code $ red_on() { printf 'NK\x01\x04\x00\x00\x00\x06red on'; }
pi@sentinel:~/course/code $ (hello; sleep 1; red_on; sleep 2) | timeout 4 nc 127.0.0.1 7009 | od -A x -t x1z
000000 4e 4b 01 01 00 00 00 08 73 65 6e 74 69 6e 65 6c  >NK......sentinel<
000010 4e 4b 01 03 00 00 00 17 00 00 01 a2 c7 c9 2f 31  >NK............/1<
000020 00 00 52 08 74 65 6d 70 65 72 61 74 75 72 65 4e  >..R.temperatureN<
000030 4b 01 02 00 00 00 00 4e 4b 01 03 00 00 00 17 00  >K......NK.......<
000040 00 01 a2 c7 c9 37 06 00 00 52 d9 74 65 6d 70 65  >.....7...R.tempe<
000050 72 61 74 75 72 65                                >rature<
000056
```

Take the pencil again, and mark where each frame begins. Which one is the answer to `red on`, and at which offset does it stand?

<details><summary>Answer</summary>The third one, the Ack. The Hello has 8 + 8 = 16 bytes and the Telemetry 8 + 23 = 31, so the Ack begins at 47. <code>od</code> counts in hexadecimal, and there 47 is <code>2f</code>, the last byte of the third row. Its length is 0, so it has only a header. If your Pi has no TMP102, the metric is called <code>cpu_temperature</code>. That is four letters more, and the Ack begins at 51, which is <code>33</code> in the dump.</details>

Then write a function `green_on` for the command `green on`, and send that. The text is not the only thing that has to change.

**3. Be a bad guest.** Four visitors from window B: a length of 4 GiB, a web browser, a command without a Hello, and one who says nothing:

```text
pi@sentinel:~/course/code $ printf 'NK\x01\x03\xff\xff\xff\xff' | nc 127.0.0.1 7009
pi@sentinel:~/course/code $ printf 'GET / HTTP/1.1\r\n\r\n' | nc 127.0.0.1 7009
pi@sentinel:~/course/code $ printf 'NK\x01\x04\x00\x00\x00\x06red on' | nc 127.0.0.1 7009
pi@sentinel:~/course/code $ nc -d 127.0.0.1 7009
```

None of them gets a single byte. The first three are thrown out at once, and the last one after five seconds. The reasons stand in window A:

```text
pi@sentinel:~/course/code $ NK_SIM=1 ./build/m09/lab_snp_node
SNP node on 127.0.0.1 port 7009
127.0.0.1:39710 connected
127.0.0.1:39710 dropped: SNP: payload too large
127.0.0.1:39714 connected
127.0.0.1:39714 dropped: SNP: bad magic
127.0.0.1:39720 connected
127.0.0.1:39720 dropped: SNP: expected Hello first
127.0.0.1:39736 connected
127.0.0.1:39736 dropped: SNP: no Hello in time
```

Behind `dropped:` stands what you have written in your exceptions. And the node is still running.

To command the LEDs from your laptop, build a tunnel there: `ssh -N -L 7009:127.0.0.1:7009 pi@sentinel.local` (module 08, lesson 6). In a second window on the laptop, define `hello` and `red_on` as in step 2, and send them: `(hello; sleep 1; red_on; sleep 2) | nc 127.0.0.1 7009`. `nc` shows the raw frames and doesn't end by itself, and until it does, the node serves no other hub. So when you have seen red, end it with Ctrl-C, and then the tunnel in the same way. PowerShell has no `printf`, so on Windows stay with window B.

> **Pi 4B limit:** Stop the node with Ctrl-C while an LED is on, and the LED may stay on. That depends on the version of the kernel (module 03). Ctrl-C ends the program at once, and the lines that switch the LEDs off don't run any more. Module 14 takes care of that. Until then, stop the hub first, and the node after it.

## Stretch goals

- Warm the TMP102, and watch the telemetry. Breathe on it, or touch the **top of the small black chip** with a clean, dry finger. Don't touch the pins or any wire (module 05). Which bytes of the frame change, and which never do?
- Write a hub in another language, with nothing but lesson 13 in your hands. Note down every question that the page doesn't answer.
- Add a command `all off` to `apply_command`. Which lines of the specification have to change? Does the version?
