# Not yet, or never

**Where we are.** You know the shape of a decoder (lesson 2), the header (lesson 6) and the limit (lesson 8). Now you put them together. Then there are two ways in which a frame can be "not there": it hasn't arrived completely, or it will never be any good. A decoder that mixes up the two either hangs up on honest partners, or waits for liars.

## The guest who is late

You have a table for eight, and it's eight o'clock. Somebody rings: "We're on our way." You wait. Somebody else rings: "We have booked at another restaurant." You don't wait for them, however early it is.

Both tables are empty at that moment. What counts is whether waiting can still help.

> **Key term — incomplete and invalid:** a frame is incomplete if more bytes can still make it good. It is invalid if no more bytes can.

That is what is *true* about the bytes. What a decoder *says* depends on when it looks. Ours judges a header only when all eight bytes are here:

| On the table | Answer of `next()` | What happens to the table |
|---|---|---|
| a part of a header, good or bad | `std::nullopt`, not yet | nothing at all |
| a whole header, and it is invalid | `ParseError`, never | nothing either, the caller hangs up |
| a good header, and a part of the payload | `std::nullopt`, not yet | nothing at all |
| a whole frame | the frame | the frame is taken off |

So `nullopt` means: there is no complete frame, and I have found nothing wrong so far. It doesn't promise that the bytes are good.

## Four questions, in this order

```text
      what waits on the table
               |
     fewer than 8 bytes?  --- yes --> not yet
               | no
     magic, version, type
     and length good?     --- no ---> never
               | yes
     whole payload here?  --- no ---> not yet
               | yes
     hand out the frame,
     move on by 8 + length
```

Each question has its place:

**Fewer than eight: no judgement.** Suppose six bytes are there, and they begin with `GE`. No byte in the world can repair that, and you could refuse already. Our decoder doesn't look yet. It says "not yet", and refuses with the eighth byte. That costs two more bytes of waiting, and buys a simple rule: a header is either incomplete, or it is judged as a whole.

**Then the whole header, at once.** Eight bytes are here, so everything that can be wrong is known. The payload can't make a wrong header right.

**Only then: is the payload here?** This question comes last, because its answer rests on the length. As long as the length hasn't been judged, you would be asking a stranger how long you should wait.

## See it in C++

`demos/not_yet_or_never.cpp` compares two orders. `header_first` follows the picture. `payload_first` does what comes to mind first: collect everything, and look at it when it is complete. Each of the three senders arrives byte by byte:

```cpp
// Three senders, byte by byte. When does a receiver know enough?
#include <cstdint>
#include <iostream>
#include <string>

#include "nk/bytes.hpp"

enum class Verdict { NotYet, Never, Complete };

// The right order: is the header here? Is it good? Is the payload here?
Verdict header_first(nk::ByteView waiting) {
  if (waiting.size() < 8) return Verdict::NotYet;
  nk::ByteReader reader(waiting);
  if (reader.u16() != 0x4E4B) return Verdict::Never;
  if (reader.u8() != 1) return Verdict::Never;
  const int type = reader.u8();
  if (type < 1 || type > 7) return Verdict::Never;
  const std::uint32_t length = reader.u32();
  if (length > 65536) return Verdict::Never;
  return reader.remaining() < length ? Verdict::NotYet : Verdict::Complete;
}

// The tempting order: first collect everything, then look at it.
Verdict payload_first(nk::ByteView waiting) {
  if (waiting.size() < 8) return Verdict::NotYet;
  nk::ByteReader reader(waiting);
  reader.bytes(4);
  const std::uint32_t length = reader.u32();
  if (reader.remaining() < length) return Verdict::NotYet;
  return header_first(waiting);
}

void watch(const std::string& who, const nk::Bytes& sent, Verdict (*judge)(nk::ByteView)) {
  std::cout << "  " << who;
  for (std::size_t arrived = 1; arrived <= sent.size(); ++arrived) {
    const Verdict verdict = judge(nk::ByteView(sent).first(arrived));
    if (verdict == Verdict::NotYet) continue;
    std::cout << (verdict == Verdict::Never ? "never" : "complete") << ", after " << arrived << " bytes\n";
    return;
  }
  std::cout << "still \"not yet\" after " << sent.size() << " bytes\n";
}

int main() {
  const nk::Bytes hub{0x4e, 0x4b, 1, 4, 0, 0, 0, 6, 'r', 'e', 'd', ' ', 'o', 'n'};
  const std::string request = "GET / HTTP/1.1\r\nHost: sentinel.local:7009\r\n\r\n";
  const nk::Bytes browser(request.begin(), request.end());
  nk::Bytes liar{0x4e, 0x4b, 1, 3, 0xff, 0xff, 0xff, 0xff};
  liar.resize(1'000'000, 'x');   // announces 4 GiB, and has begun to send them

  std::cout << "first the header, then the payload\n";
  watch("our hub     ", hub, header_first);
  watch("web browser ", browser, header_first);
  watch("liar        ", liar, header_first);
  std::cout << "first the payload, then the header\n";
  watch("our hub     ", hub, payload_first);
  watch("web browser ", browser, payload_first);
  watch("liar        ", liar, payload_first);
}
```

- `enum class Verdict` has three values, and that is the point of this lesson. A `bool` would have room for only two of them.
- The check functions only judge. They hand out nothing and take nothing off the table. In the lab, `next()` does all of it.
- `reader.remaining()` is what lies behind the header. It is compared with the length directly, and nothing is added up.
- `watch` gets a function as its last parameter. `Verdict (*judge)(nk::ByteView)` is read from the inside: `judge` is a pointer, `*`, to a function that takes a `ByteView` and returns a `Verdict`. In `main` we hand over the name `header_first` or `payload_first`, without brackets behind it, and `judge(…)` then calls that one. It is the plain form of `std::function` from module 02. It can hold a function, and no lambda that has captured something.
- `watch` gives that function one byte more each time, until there is a verdict.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m09/not_yet_or_never
first the header, then the payload
  our hub     complete, after 14 bytes
  web browser never, after 8 bytes
  liar        never, after 8 bytes
first the payload, then the header
  our hub     complete, after 14 bytes
  web browser still "not yet" after 45 bytes
  liar        still "not yet" after 1000000 bytes
```

For the honest hub both orders are the same, in every test that you make with your own program.

The browser needs eight bytes in the first order. In the second, the program sits there after the whole request, and waits for the 790,644,820 bytes that it has read out of `/ HT`. The browser is waiting as well, for its answer. Nothing is broken, nobody reports an error, and nothing happens.

The liar is the expensive one. In the second order a million bytes have been stored, and the decoder still says "not yet". The check of the length stands there, a few lines further down, and it is right. It will run when 4 GiB have arrived.

```visual
file: four-questions.html
caption: Choose a sender and an order of the questions. For which senders does the order make a difference?
text: At the top are the pieces that are still on their way. In the middle is the table as next() finds it, with eight places for the header, and below them what the length says and how much of the payload is here. At the bottom are the questions of next(), from top to bottom, with their answers, and then the result. The checks of the header are drawn as one question here. You choose the sender and the order of the last two questions.
  With every sender five bytes come first. That is no whole header, so nobody judges it, and the answer is "not yet", in both orders.
  Our hub: with eight bytes the header is complete and good, and says 6. None of the payload is here, so the answer is "not yet". With 14 bytes everything is here, and next() hands out the frame "red on". In both orders the result is the same. But with the payload first, the length is read and used before anybody has checked the header.
  Web browser, header first: after eight bytes the header is judged. 47 45 is not 4e 4b, so the answer is "never", and the caller hangs up. The length has not been read at all.
  Web browser, payload first: the letters / HT are read as a length, 790,644,820. After eight bytes and after all 45 bytes the answer is "not yet". The browser waits as well, and nobody reports an error.
  Liar, header first: the length says 4,294,967,295. That is above 65,536, so the answer after eight bytes is "never".
  Liar, payload first: the program waits for 4 GiB. After a million bytes the answer is still "not yet", and the question whether the header is good has not been asked.
  The picture is a simulation of the demo. There the bytes come one by one, and here in two or three pieces.
```

## "Not yet" changes nothing

One more thing about the word "nothing" in the table. A tempting shortcut goes like this: the header is good, so take the eight bytes off the table, and wait for the payload. The payload is late, so return `nullopt`. With the next piece, `next()` is called again, and begins at the front. Where the header was, there is payload now. The first two letters of a temperature are not `4e 4b`, and an honest partner gets thrown out.

So take off the header and the payload **together**, or nothing. Reading the eight bytes again next time costs next to nothing.

> **Common mistake:** Catching the `ParseError` of `ByteReader` and taking it for "not yet". It is true that the reader throws if the bytes run out. But then you can't tell a short frame from a bad one any more. Ask with `remaining()` before you read.

> **Pi 4B limit:** A wrong order costs an ordinary PC nothing that you would notice. On a Pi with 1 GB, a million bytes from each of a thousand callers is everything. The order of four `if`s is part of what your device can bear.

> **On the bench:** Change `liar` in the demo so that its length is `00 01 00 00`, that is 65,536 exactly. What does the first order say now, and after how many bytes? Work it out before you run it.

## Check yourself

1. The table holds `4e 4b 01 09 00 00`. What does `next()` say, and what does it say after two more bytes, `00 64`?

<details><summary>Answer</summary>First "not yet": there are only six bytes, and a part of a header isn't judged, although the wrong <code>09</code> is here already. Then "never": there is no type 9. That the 100 bytes of payload are missing doesn't matter.</details>

2. A good header says 5, and four bytes of payload are here. What may the decoder take off the table?

<details><summary>Answer</summary>Nothing. It says "not yet", and with the next byte it begins again at the header.</details>

3. Eight bytes have arrived, and then the partner says nothing more. The header is good, and it announces 5 bytes of payload. Who ends that?

<details><summary>Answer</summary>Not the decoder. For it, "not yet" is true, and it stays true. If nobody may wait that long, the program around it needs a time limit (module 08, lesson 11). With a length of 0 there would be nothing to wait for: the frame is complete with its header.</details>

## Recap

- "Not yet" and "never" are two different answers. After the first the caller goes on receiving, and after the second it hangs up.
- First the whole header, then its judgement, and then the question whether the payload is here.
- As long as the answer is "not yet", nothing is taken off the table.

After "never" the caller hangs up. Isn't that hard? One wrong byte, and the conversation is over. You could look for the next good frame. Try it.
