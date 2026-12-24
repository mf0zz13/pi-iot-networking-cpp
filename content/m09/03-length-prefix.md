# A length in front: the SNP header, read by hand

**Where we are.** Lesson 2 ended with a problem: a delimiter may not occur inside a message, and binary data can contain any byte. In module 04 you built `ByteWriter` and `ByteReader` for binary data. Now you use them to put a header in front of every message.

## The label on the parcel

A parcel has a label. The label has a fixed size and a fixed layout, so the driver can read it without opening the box. It says how big the box is.

A length-prefixed frame works the same way. A small **header** of fixed size comes first. It contains the length of the **payload**, the actual content, which follows directly after it. The receiver reads the header, learns the length, takes that many bytes, and stands exactly at the start of the next header.

The receiver never searches in the payload. So the payload may contain anything: zeros, newlines, even something that looks like another header.

## The header of SNP

From here on, the course has its own protocol: **SNP**, the Simple Node Protocol. Your Pi uses it to stream temperatures and to receive LED commands. Its header has 8 bytes, all numbers big-endian:

```text
 byte 0    1    2    3    4    5    6    7    8 ...
    +----+----+----+----+----+----+----+----+--------
    |  magic  |vers|type|  payload length   | payload
    | 4e   4b | 01 |    |      (u32)        |
    +----+----+----+----+----+----+----+----+--------
```

| Field | Size | Question it answers |
|---|---|---|
| magic | u16, always `0x4E4B` | Are we speaking SNP at all? |
| version | u8, always 1 | Which edition of the rules? |
| type | u8, 1 to 7 | What kind of message is this? |
| length | u32 | How many payload bytes follow? The 8 header bytes do not count. |

Only the length is needed to find the boundary. The other three are there because of things that go wrong in real life.

> **Key term — magic number:** a fixed value at the start of a message or file, by which a reader recognises the format. SNP uses the ASCII codes of `N` and `K`.

**Why magic?** Somebody opens your node's port in a web browser. The browser sends `GET / HT…`. Without magic, your decoder would read the first bytes as a version, a type and a huge length. With magic, the first two bytes already show that this is no SNP peer. Magic is no password. It catches accidents and not attackers, because anybody can send two correct bytes.

**Why version?** A year from now you may want a different header. Devices in the field still run the old software. With a version byte, an old device refuses the new format clearly. Without it, the old device misreads the new bytes and does something random.

**Why type?** Telemetry, commands and answers share one connection. The type says how to read the payload, before you look into it.

In C++ the types get names. You know `enum class` from module 05: a type with a fixed list of named values. New is the part after the colon. It says that a value is stored in one byte, like the field in the header:

```cpp
enum class MsgType : std::uint8_t { Hello = 1, Ack, Telemetry, Command, Ping, Pong, Error };
```

Each name is one more than the previous, so `Telemetry` is 3 and `Error` is 7. C++ does not convert between an `enum class` and a number by itself. You write it out: `static_cast<std::uint8_t>(MsgType::Command)` gives 4, and `static_cast<MsgType>(4)` gives `MsgType::Command`.

> **Common mistake:** Casting a byte from the network to `MsgType` without checking it. `static_cast<MsgType>(99)` compiles and runs, and gives you a `MsgType` that has no name. Check the number first, then cast.

## Reading a real frame by hand

These 31 bytes were captured from the node you finish in the lab. The format of the dump is the one your own `hexdump` prints:

```text
0000  4e 4b 01 03 00 00 00 17  00 00 01 a2 a6 5b 52 23
0010  00 00 54 72 74 65 6d 70  65 72 61 74 75 72 65
```

Take a pencil and cover the table below. First split off the header: the first 8 bytes. Then use its length.

| Offset | Bytes | Read as | Result |
|---|---|---|---|
| 0 | `4e 4b` | u16 | magic, correct |
| 2 | `01` | u8 | version 1 |
| 3 | `03` | u8 | type 3 = Telemetry |
| 4 | `00 00 00 17` | u32 | 0x17 = 1·16 + 7 = **23** payload bytes |

The payload starts at offset 8, and the next frame must start at 8 + 23 = 31. The dump has 31 bytes, so this is exactly one frame.

What is inside a payload depends on the type. A Telemetry payload has a time, a value and a name:

| Offset | Bytes | Read as | Result |
|---|---|---|---|
| 8 | `00 00 01 a2 a6 5b 52 23` | u64 | 1798087332387, milliseconds since 1970 |
| 16 | `00 00 54 72` | signed 32 bits | 0x5472 = 21618 thousandths = **21.618** |
| 20 | `74 65 6d 70 65 72 61 74 75 72 65` | text to the end | `temperature` |

Look at the value again: 5·4096 + 4·256 + 7·16 + 2 = 21618. We send thousandths of a degree as a whole number, so nobody has to agree on how a `double` looks in memory. Negative temperatures use two's complement (module 04): −0.5 °C is −500, on the wire `ff ff fe 0c`.

The name needs no length of its own. It is the last field, so it ends where the payload ends.

> **Pi 4B limit:** The time field comes from a computer without a battery-backed clock. Until the Pi has asked a time server over the network, the value can be wrong by days. The protocol cannot repair that, so its documentation has to say it: a receiver must not rely on this field alone.

## See it in C++

The same reading, done by your `ByteReader`. As before, `nk::Bytes` owns its bytes, and a `ByteView` only looks at somebody else's. The frame is complete here, which keeps the example short. A frame that arrives in pieces is the subject of lesson 4.

```cpp
// One real frame, captured from the node you will finish in the lab, read field by field.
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

The lines that matter:

- Four reads in the order of the table. `ByteReader` advances by itself, so the code has no offsets that could be wrong.
- Every check comes directly after its read. We do not touch the length before magic and version are fine.
- `reader.bytes(length)` cuts out the payload, and a **second** `ByteReader` works on that part only. If the payload is shorter than its fields need, `u64()` throws. It cannot read on into the next frame.
- `nk::sign_extend(…, 32)` turns the unsigned 32 bits into a signed number, so a frost of −0.5 °C does not become four million degrees.
- `payload.bytes(payload.remaining())` means "everything that is left": the last field.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m09/decode_by_hand
0000  4e 4b 01 03 00 00 00 17  00 00 01 a2 a6 5b 52 23  |NK...........[R#|
0010  00 00 54 72 74 65 6d 70  65 72 61 74 75 72 65     |..Trtemperature|

type 3, payload of 23 bytes
temperature = 21.618 at 1798087332387
0 bytes left over
```

The right-hand column shows `Tr` inside the number, because 0x54 and 0x72 happen to be printable. Bytes have no type of their own. Only the protocol says whether they are text or a number.

> **On the bench:** Change one byte in the demo, build again, and predict the result first. Try the magic, then the version. Then set the length `0x17` to `0x18`. The payload would end one byte after the data does, and `ByteReader` refuses.

## Lines or lengths?

| | Lines | Length prefix |
|---|---|---|
| You can type it with `nc` | yes | hardly |
| Any byte allowed in the payload | no | yes |
| Receiver knows the size in advance | no | yes, after 8 bytes |
| Cost per message | 1 or 2 bytes | 8 bytes here |
| Main danger | a line that never ends | a length that lies |

Neither is better in general. SNP chooses lengths because its telemetry is binary and other payloads may be added later.

## Check yourself

1. Decode `4e 4b 01 05 00 00 00 00 4e 4b`. How many complete frames are there?

<details><summary>Answer</summary>One: version 1, type 5 = Ping, length 0, so no payload. The last two bytes are the start of another frame that has not arrived completely.</details>

2. How is the command `red on` sent as an SNP frame?

<details><summary>Answer</summary><code>4e 4b 01 04 00 00 00 06 72 65 64 20 6f 6e</code>. Type 4 is Command, and the text has 6 bytes, including the space.</details>

3. The payload of a frame contains the bytes `4e 4b 01 03`. Does this confuse the receiver?

<details><summary>Answer</summary>No. The receiver takes the payload by its length and never searches inside it.</details>

## Recap

- A fixed-size header with a length finds the boundary without searching, so the payload may hold any bytes.
- Magic catches strangers, version catches old and new editions, type says how to read the payload.
- Read the header field by field and check each field before you use the next.

This frame arrived complete and honest. The next lesson handles frames that are neither.
