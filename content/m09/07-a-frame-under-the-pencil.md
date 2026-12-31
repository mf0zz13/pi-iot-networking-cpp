# A frame under the pencil

**Where we are.** You know the eight bytes in front of each SNP message (lesson 6). In this lesson you take a complete frame apart, byte by byte: first on paper, and then with your `ByteReader`. Whoever has done that once by hand finds a mistake in a decoder much faster.

## 31 bytes from a node

This frame was sent by the program that you finish in the lab. The bytes are real. The temperature isn't: the program ran with the simulated sensor (`NK_SIM=1`). It is printed as your own `hexdump` prints it:

```text
0000  4e 4b 01 03 00 00 00 17  00 00 01 a2 a6 5b 52 23
0010  00 00 54 72 74 65 6d 70  65 72 61 74 75 72 65
```

Take a pencil, and cover up the rest of the page. Separate the header first: eight bytes. Then use what it says.

## The header

| Offset | Bytes | Read as | Means |
|---|---|---|---|
| 0 | `4e 4b` | u16 | magic, correct |
| 2 | `01` | u8 | version 1 |
| 3 | `03` | u8 | type 3, Telemetry |
| 4 | `00 00 00 17` | u32 | 0x17 = 1·16 + 7 = **23** bytes follow |

The payload begins at offset 8. The next frame has to begin at 8 + 23 = 31. The dump has 31 bytes, so this is exactly one frame.

## The payload

How to read the payload depends on the type. The word **telemetry** means readings that a device sends by itself. In SNP such a reading has three fields:

| Offset | Bytes | Read as | Means |
|---|---|---|---|
| 8 | `00 00 01 a2 a6 5b 52 23` | u64 | 1798087332387, milliseconds since 1970 |
| 16 | `00 00 54 72` | 32 bits with a sign | 0x5472 = 21618 thousandths, **21.618** °C |
| 20 | `74 65 6d 70 65 72 61 74 75 72 65` | text, up to the end | `temperature` |

Some decisions are hidden in there:

- **The value is a whole number of thousandths.** So nobody has to agree on how a `double` looks in memory. Below zero it is two's complement (module 04): −0.5 °C is −500, and that is `ff ff fe 0c`.
- **Thousandths are finer than your sensor.** The TMP102 goes in steps of 0.0625 °C (module 05), so your board never sends 21.618. The simulated sensor does.
- **The time has 64 bits.** You know milliseconds since 1970 from module 05. They have not fitted into 32 bits for a long time.
- **The name has no length of its own.** It is the last field, so it ends where the payload ends. The header has said it already.

> **Key term — telemetry:** measurements that a device sends to somebody far away, without being asked each time.

## See it in C++

`demos/decode_by_hand.cpp` does with code what you have done with the pencil. The frame is complete here. Frames that arrive in pieces come in lesson 9.

```cpp
// One frame, read field by field. It comes from the node of the lab, with the simulated sensor.
#include <cstdint>
#include <iostream>
#include <string>

#include "nk/bytes.hpp"

int main() {
  const nk::Bytes frame{
      0x4e, 0x4b, 0x01, 0x03, 0x00, 0x00, 0x00, 0x17,   // header
      0x00, 0x00, 0x01, 0xa2, 0xa6, 0x5b, 0x52, 0x23,   // payload: time
      0x00, 0x00, 0x54, 0x72,                           // payload: value
      0x74, 0x65, 0x6d, 0x70, 0x65, 0x72, 0x61, 0x74, 0x75, 0x72, 0x65};
  std::cout << nk::hexdump(frame) << "\n";

  nk::ByteReader reader(frame);
  try {
    // The header says what follows. Check it before believing any of it.
    if (reader.u16() != 0x4E4B) throw nk::ParseError("not an SNP frame");
    if (reader.u8() != 1) throw nk::ParseError("a version we do not speak");
    const int type = reader.u8();
    const std::uint32_t length = reader.u32();
    std::cout << "type " << type << ", payload of " << length << " bytes\n";
    if (type != 3) throw nk::ParseError("not Telemetry, and we can read nothing else");

    // From here on we read only inside the payload, whatever comes after it.
    nk::ByteReader payload(reader.bytes(length));
    const std::uint64_t unix_ms = payload.u64();
    const double value = nk::sign_extend(payload.u32(), 32) / 1000.0;
    const std::string metric = nk::to_text(payload.bytes(payload.remaining()));
    std::cout << metric << " = " << value << " at " << unix_ms << "\n";
    std::cout << reader.remaining() << " bytes left over\n";
  } catch (const nk::ParseError& problem) {
    std::cout << "refused: " << problem.what() << "\n";
    return 1;
  }
}
```

- The reads stand in the order of the table. `ByteReader` moves on by itself, so there is no offset in the code that could be wrong.
- `reader.bytes(length)` cuts out the payload, and a **second** `ByteReader` works on that part alone. That is the most important line. If the *frame* is cut short, `reader.bytes(length)` throws. If the *payload* is too short for its fields, one of the reads from `payload` throws. None of them can read on into the next frame.
- This program understands Telemetry only, so it refuses every other type before it reads the payload. In a Command the same bytes would be text. A program that knows several types chooses here how to go on.
- `nk::sign_extend(…, 32)` turns the 32 bits into a number with a sign. Without it, a frost of −0.5 °C would become more than four million degrees.
- `payload.bytes(payload.remaining())` means "everything that is left". That is the last field.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m09/decode_by_hand
0000  4e 4b 01 03 00 00 00 17  00 00 01 a2 a6 5b 52 23  |NK...........[R#|
0010  00 00 54 72 74 65 6d 70  65 72 61 74 75 72 65     |..Trtemperature|

type 3, payload of 23 bytes
temperature = 21.618 at 1798087332387
0 bytes left over
```

In the column on the right you see `Tr` in the middle of the number, because `54` and `72` happen to be letters. Bytes don't know what they are. Only the protocol says whether `54 72` is 21618 or "Tr".

> **Common mistake:** Reading the fields from the same reader that has read the header. With good frames nothing happens. But take a Telemetry frame with only 10 bytes of payload: 8 for the time, and then `00 00`, half a value. With a reader of its own for the payload, `u64()` still works, and `u32()` throws, because it needs 4 bytes and 2 are left. With one reader for everything, `u32()` takes these 2 bytes and the first 2 of the *next* frame. We tried it: `00 00 4e 4b` is 20.043 °C. That is a believable temperature, and no error.

> **Pi 4B limit:** The time in this frame comes from a computer that has no clock with a battery. Until your Pi has asked a time server, it may be wrong by days. The protocol can't repair that. So its description has to say it, and in lesson 13 it does.

> **On the bench:** Change one byte in the demo, predict what happens, and then build and run it. First the magic, then the version, then the type. Then make `0x17` into `0x18`: the payload would end one byte behind the data. Who notices, and with which message?

## Check yourself

1. Read `4e 4b 01 05 00 00 00 00 4e 4b`. How many complete frames are there?

<details><summary>Answer</summary>One, a Ping without a payload. The last two bytes are the beginning of another frame that hasn't arrived completely.</details>

2. The bytes at offset 16 are `ff ff ff 38`. What is the temperature?

<details><summary>Answer</summary>Below zero, because the highest bit is set. <code>0xffffff38</code> is 200 below 2<sup>32</sup>, so −200 thousandths: −0.2 °C.</details>

3. The payload of some frame contains the bytes `4e 4b 01 03`. Does that confuse the receiver?

<details><summary>Answer</summary>No. It takes the payload by its length and doesn't look for anything in it.</details>

## Recap

- First the header, then as many bytes as it says, and then the fields inside.
- Give the payload a reader of its own. Then no field can reach into the next frame.
- Whole numbers with a fixed size and a fixed order can be read by every program. A `double` or a struct can't promise that.

This frame was complete, and it was honest. From now on neither is certain.
