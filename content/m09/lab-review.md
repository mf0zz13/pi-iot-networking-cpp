# Lab walkthrough: from bytes to a conversation

Keep your own version open beside this text. If your tests pass and your code looks different, compare the reasons and not the letters. The complete solution is in `m09-framing/lab/solution`. The failure messages below are real: we built each wrong version and ran the tests on it.

## The idea behind it

There are three layers, and each one knows as little as possible. The decoder knows bytes and no meaning. The session knows the rules and no sockets. `receive_and_answer` knows only that something comes in and something goes out. That is why two of the three can be tested without a network.

## TODO 1: encode a frame

```cpp
// Too much payload is a bug in our own program and not bad input, hence no ParseError.
if (frame.payload.size() > snp_max_payload) throw std::length_error("SNP payload too large");
return ByteWriter()
    .u16(snp_magic)
    .u8(snp_version)
    .u8(static_cast<std::uint8_t>(frame.type))
    .u32(static_cast<std::uint32_t>(frame.payload.size()))
    .bytes(frame.payload)
    .take();
```

The calls stand in the order of the table in the specification. The length is counted here, and nobody can hand in another one. So the sender from lesson 10, who was wrong by one, can't exist with this function.

**A wrong version people write:** no check of the size. All goes well until a payload gets too large one day. Then the *partner's* decoder refuses it and hangs up, and you look for the mistake on the wrong machine.

## TODO 2: keep what has arrived

```cpp
// Remove finished frames here, once per feed. Removing each one in next() would move the
// rest of the buffer again for every frame.
buffer_.erase(buffer_.begin(), buffer_.begin() + static_cast<std::ptrdiff_t>(consumed_));
consumed_ = 0;
buffer_.insert(buffer_.end(), data.begin(), data.end());
```

Clear up, remember that the front is clean, lay down the new piece (lesson 11). There are two ways to get it nearly right.

**Without `consumed_ = 0`** the first frame works. Then `next` begins to read too far back:

```text
  FAIL  frames: a whole conversation, one byte at a time
        unexpected exception: SNP: bad magic
```

"One whole frame, then nullopt" still passes, because it takes a second `feed` to go wrong. That is why the tests feed the same conversation in so many different ways.

**Without both lines**, so that `feed` only appends, every frame comes out right, and one test looks at the memory:

```text
  FAIL  frames: what was handed out does not stay in memory
        after 5040 KB of finished messages, the decoder still holds 8262 KB. feed() must erase what next() has handed out
```

No user would ever have reported this one. Your device would have ended after a year or so.

**Without `erase`, but with `consumed_ = 0`,** the old frames are at the front again, and `next` hands them out once more:

```text
  FAIL  frames: cut in two at every possible place
        cut after byte 11: sent 5 frames, got 6
```

## TODO 3 and 4: decode a frame

```cpp
const ByteView waiting = ByteView(buffer_).subspan(consumed_);
if (waiting.size() < snp_header_size) return std::nullopt;

// Check the header before waiting for the payload: reject nonsense as early as possible.
ByteReader reader(waiting);
if (reader.u16() != snp_magic) throw ParseError("SNP: bad magic");
if (reader.u8() != snp_version) throw ParseError("SNP: unknown version");
const std::uint8_t type = reader.u8();
if (type < static_cast<std::uint8_t>(MsgType::Hello) || type > static_cast<std::uint8_t>(MsgType::Error)) {
  throw ParseError("SNP: unknown message type");
}
const std::uint32_t length = reader.u32();
if (length > snp_max_payload) throw ParseError("SNP: payload too large");

if (reader.remaining() < length) return std::nullopt;   // the rest is still on its way
const ByteView payload = reader.bytes(length);
consumed_ += reader.position();
return Frame{static_cast<MsgType>(type), Bytes(payload.begin(), payload.end())};
```

It is the picture from lesson 9, from top to bottom: too short, header wrong, payload missing, done.

Look at the two lines with `return std::nullopt`. Until then no member has been changed. That is what "not yet changes nothing" means in code. After a `ParseError` nothing has been changed either: the bad header stays at the front, and the next call finds it again. So requirement 7 costs you no line at all.

**Wrong version 1: the limit after the waiting.** Two lines are swapped, and every honest frame still works:

```text
  FAIL  hostile: lengths over the limit, refused from the header alone
        length 65537: the first call of next() returned nullopt (it waits for more data), expected ParseError
```

**Wrong version 2: the header is taken off early.** Whoever moves `consumed_` by 8 as soon as the header is read takes payload for a header when the rest is late:

```text
  FAIL  frames: one byte at a time, and never too early
        after byte 11 of 11 next() returned nullopt, expected the frame
```

**Wrong version 3: it skips ahead.** After a bad magic `consumed_` moves on by one, and `next` tries again. That is lesson 10. The test sees a decoder that says "not yet" where it should say "never".

| Wrong version | What the test says |
|---|---|
| `>=` in place of `>` for the limit | `frames: the largest payload arrives complete`: `SNP: payload too large` |
| the type is only checked upwards | `type 0: the first call of next() returned a frame` |
| newer versions are welcome | `version 2: the first call of next() returned a frame` |
| two bytes are judged already | `hostile: fewer than 8 bytes are never judged`: `SNP: bad magic` |

A limit needs two tests: the last value that is allowed, and the first one that isn't.

## TODO 5 and 6: decode a line

```cpp
void feed(ByteView data) {
  buffer_.erase(0, consumed_);
  consumed_ = 0;
  buffer_.append(data.begin(), data.end());
}

std::optional<std::string> next() {
  const std::string_view waiting = std::string_view(buffer_).substr(consumed_);
  const std::size_t newline = waiting.find('\n');
  std::string_view line = waiting.substr(0, newline);   // everything, if there is no newline yet
  if (line.ends_with('\r')) line.remove_suffix(1);
  if (line.size() > max_line_) throw ParseError("line too long");
  if (newline == std::string_view::npos) return std::nullopt;
  consumed_ += newline + 1;
  return std::string(line);
}
```

Finished and unfinished lines take the same way. If there is no `\n`, `newline` is `npos`, and `substr(0, npos)` returns everything. Then come one `\r` and the limit, for both. Only after that does the function ask whether the line is finished.

`line` and `waiting` are views into `buffer_`. What is returned is a copy, because the next `feed` changes the buffer.

| Wrong version | What the test says |
|---|---|
| the limit only for finished lines | `expected endless.next() to throw nk::ParseError` |
| the limit before the `\r` is taken away | `the limit does not count the line ending`: `line too long` |
| every `\r` thrown away in `feed` | `stray \r: got [ab][c], expected [a\rb][c\r]` |

The second one is mean. Everything that you type on Linux works.

## TODO 7: the conversation

```cpp
if (!ready_) {
  if (frame.type != nk::MsgType::Hello) throw nk::ParseError("SNP: expected Hello first");
  ready_ = true;
  return {nk::MsgType::Hello, text_payload("sentinel")};
}
switch (frame.type) {
  case nk::MsgType::Ping:
    return {nk::MsgType::Pong, frame.payload};
  case nk::MsgType::Command:
    // A command we do not know is no reason to hang up: the framing is still intact.
    if (apply_command(nk::to_text(frame.payload))) return {nk::MsgType::Ack, {}};
    return {nk::MsgType::Error, text_payload("unknown command")};
  default:
    throw nk::ParseError("SNP: message not allowed here");
}
```

First the state, then the type. `ready_ = true` stands behind the check. The other way round, a visitor who begins with a Command is refused, and the object believes all the same that somebody has said Hello:

```text
  FAIL  session: nothing works before Hello
        test_session.cpp:44: rig.session.ready() was true, expected false
```

The unknown command *returns* a frame, and `default` *throws*. That is the line between the second and the third kind of wrong in lesson 12. If you throw for both, one typing mistake ends the conversation.

`default` stands for five types: a second Hello, Ack, Telemetry, Pong and Error. The page says "any other message", and so does the code.

## TODO 8: receive and answer

```cpp
std::array<std::uint8_t, 2048> chunk{};
const std::size_t count = nk::recv_some(hub, chunk);
if (count == 0) return false;
decoder.feed(nk::ByteView(chunk).first(count));
while (const auto frame = decoder.next()) {
  nk::send_all(hub, nk::encode_frame(session.handle(*frame)));
}
return true;
```

Everything from this module meets in these lines. The version that people write first has an `if` where the `while` stands:

```text
  FAIL  TODO 8: every frame that is complete is answered at once
        your function has received 42 bytes by now, and with them 3 complete frame(s).
        Answer 2 should be "Ack", got "(no answer)". Do you call next() until it returns nullopt?
```

The test counts what `recv` has handed over, so it knows which frames your function could answer. With a buffer of 32 bytes two of the three are complete after the first call, and that is just as right.

With a hub that waits for each answer, you would never notice. One that sends two commands at once gets the second answer when it sends a third.

| Wrong version | What the test says |
|---|---|
| no question whether `count` is 0 | `false when the hub hangs up`: `rig.turn() was true, expected false` |
| feeds the whole `chunk`, and not only `count` bytes | `one frame in, one answer out`: `SNP: bad magic`, from the zeros behind the frame |
| a new decoder for each call | `half a frame is no answer and no error`: `(no answer), expected Hello sentinel` |
| a loop around `recv_some` | `receive_and_answer() does not return` |
| catches the `ParseError` and returns false | `errors are for the caller` |

The first one is worse than it looks. After a hang-up, `poll` reports at once that there is something to read, again and again. We tried it with a hub that hung up without a Hello. The node turned in circles and kept one processor core fully busy for 4.7 seconds, until the deadline for the Hello put an end to it. All that time the next hub had to wait.

**Why receive only once?** Look at the given loop around it:

```cpp
while (true) {
  if (!session.ready() && Clock::now() >= hello_deadline) throw nk::ParseError("SNP: no Hello in time");
  if (session.ready() && Clock::now() >= next_reading) {
    const nk::Reading reading = bench.temperature->read();
    nk::send_all(hub, nk::encode_frame({nk::MsgType::Telemetry, telemetry_payload(reading)}));
    next_reading = Clock::now() + reading_interval;
  }
  if (!wait_for_data(hub, session.ready() ? next_reading : hello_deadline)) continue;
  if (!receive_and_answer(hub, decoder, session)) return;
}
```

The node has two jobs: a reading every two seconds, and an answer to every command at once. If it stood in `recv_some`, the readings would stop. So it waits with `poll` and a time limit, as you did for the button in module 03: "wake me when something comes, or when the next reading is due". The deadline for the Hello uses the same wait.

`send_limit` belongs to `set_io_timeout`. It ends a `send` in which not one byte moves for five seconds. That happens when all buffers on the way are full, long after the hub has stopped reading.

**One case has no clock.** We sent a Hello, then a header that announces 65,536 bytes, and then nothing. After 13 seconds this hub was still connected, and got its readings. The decoder is right, the frame may still come. And the node wants it so: a quiet hub is welcome. In memory it costs a limited amount. But it has the only place, and the next hub waits. That is the price of serving one at a time, and modules 12 and 13 are about it.

This is what the node printed during the visit in "On the bench", step 1:

```text
pi@sentinel:~/course/code $ NK_SIM=1 ./build/m09/lab_snp_node
SNP node on 127.0.0.1 port 7009
127.0.0.1:35072 connected
[red] ON
[green] ON
127.0.0.1:35072 left
[red] off
[green] off
```

> **Pi 4B limit:** Your decoder needs about 200 KiB for a client that sends the largest frames, as long as you receive in small pieces and empty it after each one (lesson 8). That is a result of this lab, and not a small one. In modules 12 and 13 many clients come at once, and you can work out beforehand what they cost.

## Where this goes next

`nk/framing.hpp` is finished. The later modules use it as it is:

| Module | Uses |
|---|---|
| 10 | your node, which can then be found without knowing its address |
| 12 and 13 | `LineDecoder`, one for each of many clients |
| 14 | the Ping and Pong frames, to notice that a partner is gone |
| 15 and 17 | `feed` and `next` as a shape, for HTTP and for MQTT |

And keep the three questions. Is enough here to judge? Is it good? Is it complete? They come back, in this order, wherever bytes arrive from outside.
