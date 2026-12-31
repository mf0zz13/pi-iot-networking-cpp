# Never skip ahead

**Where we are.** If a header is wrong, your decoder says "never", and the caller hangs up (lesson 9). That looks wasteful. The next frame surely begins somewhere further on, and it begins with `4e 4b`. Why not look for it? In this lesson you do that, and a command is obeyed that nobody has given.

## The page that is missing

Somebody reads a letter to you over the phone, and the line crackles. You have lost your place. "I'll go on at the next sentence that begins with *Dear*," you think. But inside this letter another letter is quoted, and that one begins with *Dear*, too. You go on reading there, and take a quotation for the letter.

A payload may contain any byte. That was the point of the length (lesson 5). So it may also contain `4e 4b`, and even a complete frame.

## How does a header get wrong at all?

TCP hands over the bytes in order, and leaves no gap between them. So a wrong header is not a disturbance on the line. There are three possibilities:

- It is a stranger who doesn't speak SNP. Then there is no next frame.
- It is a partner whose program has a mistake. Then you can't know where it goes on.
- It is **your own** decoder that has lost its place. Then the partner is honest, and the header was good. You are only looking beside it. Taking the header off too early does that (lesson 9), and so does a mistake that you meet in lesson 11.

For the conversation the three are the same: nobody knows where the next frame begins. For you they aren't. Before you blame the partner, test your decoder with single bytes.

A typical mistake of the second kind: a text in C has an invisible zero at its end. Somebody counts it, and doesn't send it. The length is too large by one.

## See it in C++

`demos/skip_ahead.cpp` writes two frames. The first is a Hello, and its length may be wrong. The second is a Ping. A Ping may carry any bytes, and the partner sends them back. This one carries fourteen bytes that look like a frame of their own:

```cpp
// A header is wrong. Hang up, or skip ahead to the next "NK"? Both receivers get the same bytes.
#include <cstdint>
#include <iostream>
#include <string_view>

#include "nk/bytes.hpp"

constexpr std::uint8_t hello = 1, command = 4, ping = 5;
constexpr std::size_t mistake = 1;   // by so much the length of the hello is too large in the second half

// `length` is a parameter of its own, so that a sender in this demo can get it wrong.
void write_frame(nk::ByteWriter& out, std::uint8_t type, nk::ByteView payload, std::size_t length) {
  out.u16(0x4E4B).u8(1).u8(type).u32(static_cast<std::uint32_t>(length)).bytes(payload);
}

nk::Bytes stream(std::size_t too_much) {
  // A ping may carry any bytes, and the answer brings them back. This one carries bytes that
  // look like a frame of their own: the command "red on".
  nk::ByteWriter cargo;
  write_frame(cargo, command, nk::as_bytes("red on"), 6);
  nk::ByteWriter out;
  write_frame(out, hello, nk::as_bytes("hub"), 3 + too_much);
  write_frame(out, ping, cargo.view(), cargo.size());
  return out.take();
}

void receive(nk::ByteView data, bool skips_ahead) {
  std::size_t at = 0;
  std::size_t skipped = 0;
  while (data.size() - at >= 8) {
    nk::ByteReader reader(data.subspan(at));
    if (reader.u16() != 0x4E4B) {
      if (!skips_ahead) {
        std::cout << "    wrong header: hang up\n";
        return;
      }
      ++at;   // perhaps it begins one byte later?
      ++skipped;
      continue;
    }
    if (skipped > 0) std::cout << "    wrong header: skipped " << skipped << " bytes, found an NK\n";
    skipped = 0;
    reader.u8();   // the version
    const int type = reader.u8();
    const nk::ByteView payload = reader.bytes(reader.u32());
    if (type == hello) std::cout << "    hello from " << payload.size() << " bytes of name\n";
    if (type == ping) std::cout << "    ping with " << payload.size() << " bytes\n";
    if (type == command) std::cout << "    COMMAND \"" << nk::to_text(payload) << "\": a device would obey now\n";
    at += reader.position();
  }
}

int main() {
  std::cout << "every length is right\n  hangs up on errors\n";
  receive(stream(0), false);
  std::cout << "  skips ahead\n";
  receive(stream(0), true);
  std::cout << "the length of the hello is too large by " << mistake << "\n  hangs up on errors\n";
  receive(stream(mistake), false);
  std::cout << "  skips ahead\n";
  receive(stream(mistake), true);
}
```

- `write_frame` takes the length as a parameter of its own. Your `encode_frame` in the lab won't, and that is on purpose: it counts by itself, so nobody can get it wrong.
- `cargo` is a complete command frame. It goes into the Ping as payload, as fourteen ordinary bytes.
- `receive` is no streaming decoder. All bytes are here already, so the demo can be short.
- No pin is touched in this demo. Where a device would switch an LED, it prints a line.
- With `skips_ahead` it moves on by one byte after a wrong header, and tries again.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m09/skip_ahead
every length is right
  hangs up on errors
    hello from 3 bytes of name
    ping with 14 bytes
  skips ahead
    hello from 3 bytes of name
    ping with 14 bytes
the length of the hello is too large by 1
  hangs up on errors
    hello from 4 bytes of name
    wrong header: hang up
  skips ahead
    hello from 4 bytes of name
    wrong header: skipped 7 bytes, found an NK
    COMMAND "red on": a device would obey now
```

In the first half all lengths are right. Both receivers do the same, and neither looks into the Ping. Its cargo is cargo.

In the second half the Hello says 4 and has only 3 bytes. So the reader takes one byte too many, the `4e` of the next frame. After that it stands at `4b 01 05`, and that is no header.

The first receiver hangs up. The second goes looking. It passes over the rest of the Ping's header, finds `4e 4b`, and is pleased. But what it has found lies in the *payload*. It takes it for a command, and nobody has given that command. On your board the red LED would be on now.

```visual
file: skip-ahead.html
caption: The frames show where the two messages really begin. The finger shows where the reader believes that the next one begins.
text: At the top are the 33 bytes of the demo. One frame goes around the Hello, with its header and the name "hub", and one around the Ping, with its header and its cargo of 14 bytes. The cargo looks like a command frame of its own, "red on". A finger stands on the byte that the reader looks at next. At the bottom are the fields of the reader: where the finger stands, what it sees there, what it took last, and the red LED. You choose between a right length, and a wrong one with two kinds of reader.
  Length right, step 1: the Hello says 3. The finger goes over header and name, and stands on byte 11, exactly on the header of the Ping.
  Step 2: the Ping says 14. The finger goes over the cargo to the end, and the reader doesn't look into it. The LED stays off.
  Length wrong, step 1: the Hello says 4 and has only 3 bytes of name. The reader also takes the 4e of the Ping, and stands on byte 12. It sees 4b 01, and that is no header.
  Hang up, step 2: the reader ends the conversation. The LED stays off.
  Skip ahead, step 2: the reader goes on, byte by byte, skips 7 bytes, and finds a 4e 4b at byte 19. But that is inside the frame of the Ping, at the beginning of its cargo.
  Step 3: it takes the cargo for a command, and the red LED goes on. Nobody has given that command.
  The picture is a simulation of the demo. The LED shows what a device would do. The demo itself only prints a line.
```

It was an accident here. An attacker does it on purpose. If your device passes on names, notes or pings from strangers, a stranger can put a frame into them. All that is missing then is one wrong length.

## So: hang up

After a wrong header, nobody knows where the next frame begins. That can't be repaired. A new connection can: it begins with an empty table and a header at the front. An honest partner calls again, and has lost a second.

In code, that has three consequences:

| Who | Does |
|---|---|
| the decoder | throws `ParseError`, and leaves the bad header where it is. If somebody calls `next()` once more, it throws again |
| the conversation | ends |
| the server | goes on, with the next visitor (module 08, lesson 7) |

The first line makes the mistake hard to overlook. A caller who swallows the exception and goes on gets it again with the next call, and with every one after that.

> **Common mistake:** Throwing away the *whole* table after an error and staying connected, so as to "begin afresh". The next piece then begins somewhere in the middle of a frame. You have skipped ahead as well, only further.

## Lines are different

With lines you *could* go on. The next `\n` is a true boundary, because a `\n` never occurs inside a line. That is an advantage of the end mark, and it is the reason why your LED server could answer `ERR unknown command` and go on. But for a line that is too long our `LineDecoder` says "never" as well. Somebody who sends 4096 letters without an end isn't typing commands.

> **Pi 4B limit:** Your device stands somewhere without a screen. If it skips over errors in silence, nobody finds out that its partner has a mistake. If it hangs up with a line in its log, somebody sees it on the first day.

> **On the bench:** Set `mistake` to `2`, build, and look at how many bytes are skipped now. Can you find a payload for the Ping with which the skipping receiver finds *nothing*?

## Check yourself

1. Could you make magic longer, 16 bytes in place of 2, so that skipping ahead is safe?

<details><summary>Answer</summary>It would be safer against accidents. It is no help against somebody who puts the 16 bytes into a payload on purpose. They stand in the description of the protocol.</details>

2. The decoder throws, and the bad header stays on the table. Why not take it off?

<details><summary>Answer</summary>Then the next call of <code>next()</code> would begin right behind it, and read whatever is there as a header. That is skipping ahead by eight bytes.</details>

3. Two good frames stand in front of the bad header. What does the caller get?

<details><summary>Answer</summary>Both of them, one after the other, and then the exception. What came before the mistake was right, and it is used.</details>

## Recap

- After a wrong header nobody knows where the next frame begins.
- Whoever looks for magic can find it in a payload, by accident or because somebody put it there.
- Hang up. A new connection is the only place where you know for certain that a header stands at the front.

The decoder knows now what it hands out, what it waits for, and what it refuses. One thing remains: somebody has to clear the table.
