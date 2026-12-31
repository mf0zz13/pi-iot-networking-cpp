# At ten degrees it breaks

**Where we are.** Lines are a good answer as long as people type them (lessons 2 to 4). But your device wants to send readings, and a reading is two raw bytes from the sensor. In this lesson you send three of them as lines, and one gets broken on the way. Then you turn the idea round: you don't mark the end, you say the length first.

## The sheet that tears itself

Suppose you separate your notes with a line of stars. That works, until a note contains a line of stars. Then the reader ends the note there, in the middle, and takes the rest for the next one.

An end mark has one condition: it may **never occur inside a message**. With typed commands you can promise that. With raw bytes you can't. A byte can have any of its 256 values, and `0a` is one of them.

When does the TMP102 send an `0a`? In its first byte stand the whole degrees (module 05). So whenever it is between 10 and 11 degrees.

## Say how much is coming

The other way round, there is no mark at all. A number in front says how many bytes follow. The reader takes that many, **without looking at them**, and then stands exactly in front of the next number:

```text
 end mark       09 00 |0a|  0a 00 |0a|  0b 00 |0a|
                             ^ who can tell these apart?

 length first  |02| 09 00  |02| 0a 00  |02| 0b 00
                            ^ take two, whatever they are
```

> **Key term — length prefix:** a number in front of a message that says how many bytes it has. The bytes of the message can then be anything at all.

You did this once before, in module 04, for the name `porch` inside a message. Now it is the message itself that gets a length.

## See it in C++

`demos/ten_degrees.cpp` sends 9, 10 and 11 degrees both ways, and reads them again:

```cpp
// Three raw readings of the TMP102, sent in two ways: with an end mark, and with a length in front.
#include <iostream>
#include <vector>

#include "nk/bytes.hpp"
#include "nk/sensor.hpp"

constexpr std::uint8_t newline = 0x0a;

// Two bytes each, as the sensor sends them (module 05): 9, 10 and 11 degrees.
const std::vector<nk::Bytes> readings{{0x09, 0x00}, {0x0a, 0x00}, {0x0b, 0x00}};

nk::Bytes with_end_marks() {
  nk::ByteWriter out;
  for (const nk::Bytes& reading : readings) out.bytes(reading).u8(newline);
  return out.take();
}

nk::Bytes with_lengths() {
  nk::ByteWriter out;
  for (const nk::Bytes& reading : readings) {
    out.u8(static_cast<std::uint8_t>(reading.size())).bytes(reading);
  }
  return out.take();
}

void show(nk::ByteView message) {
  std::cout << "    " << message.size() << " bytes: ";
  if (message.size() == 2) {
    std::cout << nk::decode_tmp102(message) << " C\n";
  } else {
    std::cout << "that is no reading\n";
  }
}

int main() {
  const nk::Bytes marked = with_end_marks();
  std::cout << "a newline behind each reading\n" << nk::hexdump(marked);
  nk::Bytes message;
  for (const std::uint8_t byte : marked) {
    if (byte == newline) {   // is this the end mark, or a part of the reading? Nobody can tell
      show(message);
      message.clear();
    } else {
      message.push_back(byte);
    }
  }

  const nk::Bytes measured = with_lengths();
  std::cout << "a length in front of each reading\n" << nk::hexdump(measured);
  nk::ByteReader reader(measured);
  while (reader.remaining() > 0) {
    const std::size_t length = reader.u8();
    show(reader.bytes(length));   // take that many, and do not look at them
  }
}
```

- `decode_tmp102` is your function from module 05. It wants exactly two bytes.
- In the first loop, the comparison `byte == newline` has no chance to be right. The information isn't in the bytes.
- In the second loop, `reader.bytes(length)` steps over the reading. Nobody compares anything with anything.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m09/ten_degrees
a newline behind each reading
0000  09 00 0a 0a 00 0a 0b 00  0a                       |.........|
    2 bytes: 9 C
    0 bytes: that is no reading
    1 bytes: that is no reading
    2 bytes: 11 C
a length in front of each reading
0000  02 09 00 02 0a 00 02 0b  00                       |.........|
    2 bytes: 9 C
    2 bytes: 10 C
    2 bytes: 11 C
```

Read the first hexdump with your finger. `09 00 0a` is a reading with its end. Then comes `0a 00 0a`, the ten degrees, and the decoder ends the message in front of it and once more behind the `00`. Three readings were sent, four messages arrive, and two of them are rubbish.

The 11 degrees are right again. That is what makes such a mistake so hard to find. It repairs itself, and the report says "on some spring mornings two values are strange".

In the second half all three are right, and it costs the same number of bytes: one for each reading.

```visual
file: ten-degrees.html
caption: Three readings on the tape. The lines above it show where each one really begins and ends. Does the reader cut there, too?
text: At the top is the tape with nine bytes. Lines above it show which bytes belong to 9, 10 and 11 degrees. A finger under the tape shows what the reader looks at next. At the bottom is the list of the messages that the reader makes of it. You choose between a newline behind each reading and a length in front.
  Newline behind, the tape is 09 00 0a 0a 00 0a 0b 00 0a. Step 1: the finger finds the first 0a. In front of it are 09 00, that is 9 degrees, and right.
  Step 2: the next byte is an 0a again. It is the first byte of ten degrees, but the reader takes it for an end mark. The message has 0 bytes, and is no reading.
  Step 3: the reader finds the true end mark. In front of it is only the 00. This message has 1 byte, and is no reading either.
  Step 4: 0b 00 are 11 degrees, and right again. Three readings were sent, and four messages came out.
  Length in front, the tape is 02 09 00 02 0a 00 02 0b 00. In each of the three steps the reader reads the 02, takes two bytes without looking at them, and stands in front of the next length. 9, 10 and 11 degrees come out right, and the 0a in the middle disturbs nobody.
  Both tapes have nine bytes. The picture is a simulation of the demo.
```

> **Common mistake:** Choosing a rarer end mark, such as `ff` or a sequence of three bytes. It makes the mistake rarer, and so harder to find. As long as a message may contain any byte, no mark is safe.

## Two other ways out

You could also keep the end mark:

- **Write numbers as text.** `10.0` has no `0a` in it. Many protocols do that, and for small devices it is often a good decision. It costs more bytes, and both sides have to turn text into numbers.
- **Replace the forbidden byte.** Choose one byte as a signal, say `1b`. For each `0a` in the message send `1b 6e`, **and for each `1b` send `1b 1b`**. The other end turns both back. Some protocols do that, too. Both sides have to look at every byte.

The second half of that rule is easily forgotten. Without it, two different messages look the same on the way, and nobody can turn them back:

```text
 message          0a 1b 6e         1b 6e 0a
 only 0a replaced 1b 6e 1b 6e      1b 6e 1b 6e
 1b replaced, too 1b 6e 1b 1b 6e   1b 1b 6e 1b 6e
```

So which one do you take?

| | Lines | Length in front |
|---|---|---|
| can be typed with `nc` | yes | hardly |
| any byte in the message | no | yes |
| you know the size in advance | no | yes |
| what goes wrong | a line without an end | a length that lies |

Neither is better in general. If a person is at one end, take lines. For readings from a sensor, and for everything that you may want to send one day, take lengths. In the lab you build both.

> **Pi 4B limit:** A length saves work, too. A reader of lines looks at every byte, to see whether it is the end. A reader with a length jumps. With 31 bytes for a reading you won't notice, and with a picture from a camera you will.

> **On the bench:** Your room probably has about 21 degrees, so the first byte of a reading is `15`. Which end mark would break *there*? Change `newline` in the demo to that value and the readings to 20, 21 and 22 degrees, and see it happen.

## Check yourself

1. Somebody sends the length as **text**, and then the message: `2`, then the two bytes. What is still missing?

<details><summary>Answer</summary>The end of the number. Is it <code>2</code>, or the beginning of <code>25</code>? A number that may have one digit or several needs an end mark itself. Always three digits, <code>002</code>, would do as well: that is a fixed size, and so is our one byte.</details>

2. A length prefix has one byte. How long can a message be?

<details><summary>Answer</summary>255 bytes. The size of the length field is a limit for the message, and so it has to be chosen with care.</details>

3. One byte gets lost in the middle of a stream with lengths. What happens to the messages after that? (TCP doesn't let it happen, but a mistake in a sender does.)

<details><summary>Answer</summary>Nobody can say, and that is the trouble. Take the <code>09</code> out of our tape. The reader takes <code>00 02</code> for the first reading, and then the <code>0a</code> for a length, and waits for ten bytes. It may hit a true boundary again by accident, and read a later message correctly. But it can't know that. With an end mark you would be right again at the next one, for certain. Lesson 10 is about that.</details>

## Recap

- An end mark may not occur inside a message. For raw bytes nobody can promise that.
- With a length in front, the reader takes that many bytes and looks at none of them.
- Lines for people, lengths for data.

One byte in front is enough to find the end. For a protocol that has to last for years, we want to know a little more before we believe anything.
