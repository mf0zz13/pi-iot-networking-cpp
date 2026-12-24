# Lab walkthrough: from bytes to a conversation

Compare this with your own version. If yours passes the tests and reads differently, that is fine. Pay most attention to the wrong versions: each of them looks reasonable, and each one is refused by a test for a reason.

## TODO 1: encode a frame

```cpp
inline Bytes encode_frame(const Frame& frame) {
  // Too much payload is a bug in our own program and not bad input, hence no ParseError.
  if (frame.payload.size() > snp_max_payload) throw std::length_error("SNP payload too large");
  return ByteWriter()
      .u16(snp_magic)
      .u8(snp_version)
      .u8(static_cast<std::uint8_t>(frame.type))
      .u32(static_cast<std::uint32_t>(frame.payload.size()))
      .bytes(frame.payload)
      .take();
}
```

The order of the calls is the table from the specification. `ByteWriter` does the byte order, so there is no shifting here.

The size check comes first, and it throws `std::length_error`. If our program builds a frame of 65537 bytes, the bug is in our program. A `ParseError` would send the reader of the log looking for a bad client.

**A wrong version:** no check at all. Everything works until one day a payload is too large. Then our own decoder on the other side refuses the frame and hangs up, and the error shows up on the wrong machine. The test `65536 bytes of payload are allowed, 65537 are a length_error` finds it here.

## TODO 2: keep what arrived

```cpp
  void feed(ByteView data) {
    // Remove finished frames here, once per feed. Removing each one in next() would move the
    // rest of the buffer again for every frame.
    buffer_.erase(buffer_.begin(), buffer_.begin() + static_cast<std::ptrdiff_t>(consumed_));
    consumed_ = 0;
    buffer_.insert(buffer_.end(), data.begin(), data.end());
  }
```

Three steps: remove what has been handed out, remember that the front is clean again, append the new bytes. `feed` has no opinion about the content.

**A wrong version:** forgetting `consumed_ = 0`. The first frames work. Then `next()` starts reading too far back in the buffer, in the middle of a frame, or even outside it:

```text
  FAIL  frames: a whole conversation, one byte at a time
        unexpected exception: SNP: bad magic
  FAIL  frames: cut in two at every possible place
        unexpected exception: SNP: bad magic
  FAIL  frames: 1000 at once, plus the first byte of another
        unexpected exception: SNP: bad magic
  FAIL  frames: pieces of random size
        unexpected exception: SNP: bad magic
18/22 passed
```

"One frame, then nullopt" still passes, because the error needs a second `feed`. This is why the tests feed one conversation in so many different ways.

## TODO 3 and 4: decode a frame

```cpp
  std::optional<Frame> next() {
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
  }
```

Follow the diagram from lesson 4 down the page: too short, header wrong, payload missing, done.

`waiting` is a view of the bytes that nobody has taken yet. The reader starts there, so `reader.position()` counts from the start of this frame. After `reader.bytes(length)` it is 8 + length, which is exactly how far `consumed_` has to move.

Look at the two `return std::nullopt` lines. Before both of them, no member variable has been changed. That is what "wait and lose nothing" means in code.

After a `ParseError`, nothing has been changed either. The bad header stays at the front, so the next call finds it again and throws again. Requirement 7 costs no extra line.

**Wrong version 1: checking the length too late.**

```cpp
    if (reader.remaining() < length) return std::nullopt;
    if (length > snp_max_payload) throw ParseError("SNP: payload too large");
```

The two lines are swapped, and every honest frame still works. A length of 4 GiB now gives `nullopt`, "please send more", and the check is reached after 4 GiB have been stored. The test feeds 8 bytes and nothing else:

```text
  FAIL  hostile: lengths over the limit, refused from the header alone
        length 65537: the first call of next() returned nullopt (it waits for more data), expected ParseError
21/22 passed
```

**Wrong version 2: taking the header off the table early.** Some solutions move `consumed_` by 8 as soon as the header has been read. If the payload is late, the next call reads payload bytes as a header:

```text
  FAIL  frames: one byte at a time, and never too early
        after byte 11 of 11 next() returned nullopt, expected the frame
  FAIL  frames: a whole conversation, one byte at a time
        unexpected exception: SNP: bad magic
  FAIL  frames: cut in two at every possible place
        unexpected exception: SNP: bad magic
  FAIL  frames: pieces of random size
        unexpected exception: SNP: bad magic
  FAIL  hostile: a length that promises more than arrives only means waiting
        after byte 5: sent 1 frames, got 0
17/22 passed
```

If you want to do it this way, you must remember "header done, waiting for 23 bytes" in member variables. That works. It is more state, and reading 8 bytes again costs nothing.

**Wrong version 3: `>=` instead of `>` for the limit.** Then 65536 is refused, although the specification allows it. One test sends the largest legal frame. Limits always deserve two tests: the last value that is allowed, and the first that is not.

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

The clever part is that finished and unfinished lines share one path. If there is no `\n`, `newline` is `npos`, and `substr(0, npos)` returns everything that waits. The same two lines then remove one `\r` and check the limit. Only afterwards does the function ask whether the line is complete.

`line` and `waiting` are views into `buffer_`. The function returns a `std::string`, a copy, because the next `feed` changes the buffer.

**Wrong version 1:** checking the limit only for complete lines. A peer that never sends `\n` then fills the memory. The tests send five characters to a decoder with a limit of four, without a line end, and expect the exception at once.

**Wrong version 2:** comparing the size before removing the `\r`:

```text
  FAIL  lines: the limit does not count the line ending
        unexpected exception: line too long
21/22 passed
```

This one is mean, because everything typed on Linux works.

## TODO 7: the conversation

```cpp
  nk::Frame handle(const nk::Frame& frame) {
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
  }
```

State first, then type. The first block deals with everything before Hello and leaves the function in both cases, so the `switch` can rely on `ready_`.

`ready_ = true` comes after the check. If you set it first, a client that starts with a Command is refused once, but the object believes that Hello has happened:

```text
  FAIL  session: nothing works before Hello
        test_session.cpp:39: rig.session.ready() was true, expected false
5/6 passed
```

The unknown command returns a frame and does not throw. That is the difference between the second and the third level of "wrong" in lesson 5. If you throw here, one typing mistake ends the connection, and the test `an unknown command is an Error reply, and the conversation goes on` fails.

`default` covers five types: a second Hello, Ack, Telemetry, Pong and Error. The specification says "any other message", and the code says the same.

## How the node uses it

This part was given. It is worth reading, because it puts everything together:

```cpp
void serve(int client, nk::Bench& bench) {
  nk::set_io_timeout(client, milliseconds(5000));   // a client that never reads may not stay either
  NodeSession session(*bench.red, *bench.yellow, *bench.green);
  nk::FrameDecoder decoder;
  std::array<std::uint8_t, 2048> chunk{};
  const Clock::time_point hello_deadline = Clock::now() + hello_limit;
  Clock::time_point next_reading = Clock::now();

  while (true) {
    if (!session.ready() && Clock::now() >= hello_deadline) throw nk::ParseError("SNP: no Hello in time");
    if (session.ready() && Clock::now() >= next_reading) {
      const nk::Reading reading = bench.temperature->read();
      nk::send_all(client, nk::encode_frame({nk::MsgType::Telemetry, telemetry_payload(reading)}));
      next_reading = Clock::now() + reading_interval;
    }

    if (!wait_for_data(client, session.ready() ? next_reading : hello_deadline)) continue;
    const std::size_t n = nk::recv_some(client, chunk);
    if (n == 0) return;
    decoder.feed(nk::ByteView(chunk).first(n));
    while (const auto frame = decoder.next()) {
      nk::send_all(client, nk::encode_frame(session.handle(*frame)));
    }
  }
}
```

- One program has to do two things: send a reading every two seconds, and react to commands at once. If it blocked in `recv_some`, the telemetry would stop. So it waits with `poll` and a timeout, as you did for the button in module 03: "wake me when data arrives, or when the next reading is due".
- The time limit for Hello uses the same wait. A client that says nothing is dropped after five seconds. `poll` cannot help with a client that never *reads*; the timeout from module 07 covers that.
- The replies come from `session.handle`, and the bytes from `encode_frame`. `serve` itself knows nothing about types or LEDs, apart from telemetry.

This is what a session looked like on a simulated bench. The hub:

```text
Hello from sentinel
> red on
Telemetry temperature 21.000 C at 1798087677710
Ack
> purple on
Error: unknown command
> green on
Ack
Telemetry temperature 21.209 C at 1798087679712
Telemetry temperature 21.416 C at 1798087681714
```

The first Telemetry arrives between `> red on` and its Ack. That is rule 4 of the specification, in the wild. And the node, after three more visitors that were not so polite (a web request, a length of 4 GiB, and a command without Hello):

```text
SNP node on 127.0.0.1 port 7009
127.0.0.1:60580 connected
[red] ON
[green] ON
127.0.0.1:60580 left
[red] off
[green] off
127.0.0.1:37816 connected
127.0.0.1:37816 dropped: SNP: bad magic
127.0.0.1:37826 connected
127.0.0.1:37826 dropped: SNP: payload too large
127.0.0.1:37842 connected
127.0.0.1:37842 dropped: SNP: expected Hello first
```

The lights go off when a client leaves, and the node is still running.

> **Pi 4B limit:** Your decoder needs less than about 200 KiB for one client, whatever that client sends. That number is the result of this lab. On a board with 1 or 2 GB, it means that later modules can serve many clients at once and you can calculate in advance what they cost.

> **Common mistake:** Stopping the node with Ctrl-C while an LED is on, and wondering why it may stay on. Ctrl-C ends the process at once, so the cleanup code never runs. Module 14 deals with that. Until then, start and stop a hub once more before you stop the node.

## Where this goes next

- `nk/framing.hpp` is finished and will not change again. The two functions `feed` and `next` will: they come back in every parser for a TCP stream that you write, among them HTTP in module 15 and MQTT in module 17.
- The order "enough bytes? sensible? complete?" is the same in all of them.
- The node still serves one hub at a time. A second hub waits in the backlog until the first one leaves. Modules 12 and 13 change that, and your decoder is ready: one `FrameDecoder` per connection.
- The hub has to know the node's address. In module 10, the Pi learns to announce itself.
