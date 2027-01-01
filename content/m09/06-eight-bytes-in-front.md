# Eight bytes in front

**Where we are.** A length in front of each message solves the problem of the end (lesson 5). From here on the course has a protocol of its own: **SNP**, the Simple Node Protocol. Your Pi will use it to send temperatures and to take commands for its LEDs. The Pi is called the **node** here, and the program that calls it is the **hub**. So the node listens, like your server in module 08. But later it also sends readings that nobody has asked for. Both programs can run on the same Pi.

In front of each message stand eight bytes, and only four of them are the length. This lesson is about what the other four are for.

## The label on the parcel

A parcel has a label. It always has the same size, and everything stands at a fixed place. So the driver can read it without opening the box. How large the box is stands on it, but that isn't all: also who sends it, and whether it has to be kept cool.

> **Key term — header and payload:** the header is the part in front that describes the message, as in module 06. The payload is the content that follows.

Some headers in module 06 could vary in length, and had to say how long they were. The one of SNP always has eight bytes. So a receiver knows from the start how many bytes to wait for.

The header of SNP. All numbers have the highest byte first, as in module 04:

```text
 byte  0    1    2    3    4    5    6    7    8 ...
     +----+----+----+----+----+----+----+----+--------
     |  magic  |vers|type|  payload length   | payload
     | 4e   4b | 01 |    |       u32         |
     +----+----+----+----+----+----+----+----+--------
```

| Field | Question that it answers |
|---|---|
| magic, u16, always `4e 4b` | Are we speaking SNP at all? |
| version, u8, always 1 | Which edition of the rules? |
| type, u8, from 1 to 7 | What kind of message is this? |
| length, u32 | How many bytes follow? The eight header bytes don't count |

To find the next message, the length is enough. The other three are there because of things that go wrong in real life.

**Magic.** Somebody types the address of your Pi into a web browser, with your port. The browser sends `GET / HTTP/1.1`. A decoder that looks only for a length would take some of these letters for one. With magic, the first two bytes show that a stranger is calling. `4e 4b` are the letters `NK`.

> **Key term — magic number:** fixed bytes at the start of a message or a file, by which a reader recognises the format.

**Version.** In a year you may want a different header. Then old devices are still out there, with the old program. With a version byte they can say "that is too new for me". Without it they read the new bytes by the old rules, and do something at random.

**Type.** Temperatures, commands and answers all go over the same connection. The type says how the payload has to be read, before you look into it.

## Names for the types

In C++ the types get names. You know `enum class` since module 01. New is the part after the colon:

```cpp
enum class MsgType : std::uint8_t { Hello = 1, Ack, Telemetry, Command, Ping, Pong, Error };
```

It says that such a value is stored in **one byte**, like the field in the header. Each name is one more than the one before, so `Telemetry` is 3 and `Error` is 7. C++ doesn't turn such a value into a number by itself. You write it out, in both directions:

| You have | You write | You get |
|---|---|---|
| `MsgType::Command` | `static_cast<std::uint8_t>(type)` | `4` |
| `4` | `static_cast<MsgType>(4)` | `MsgType::Command` |
| `99` | `static_cast<MsgType>(99)` | a `MsgType` without a name |

The last line compiles, and there is no error when it runs. So look at the number first, and turn it into a `MsgType` afterwards.

## See it in C++

`demos/who_is_calling.cpp` looks at the first eight bytes of four callers:

```cpp
// Reads the first eight bytes of several callers. Which of them speak SNP?
#include <cstdint>
#include <iostream>
#include <string>

#include "nk/bytes.hpp"

enum class MsgType : std::uint8_t { Hello = 1, Ack, Telemetry, Command, Ping, Pong, Error };

nk::Bytes make_header(MsgType type, std::uint32_t payload_length) {
  return nk::ByteWriter()
      .u16(0x4E4B)                            // magic: "NK"
      .u8(1)                                  // version
      .u8(static_cast<std::uint8_t>(type))
      .u32(payload_length)                    // what follows. These eight bytes do not count
      .take();
}

std::string judge(nk::ByteView header) {
  nk::ByteReader reader(header);
  if (reader.u16() != 0x4E4B) return "not SNP";
  const int version = reader.u8();
  if (version != 1) return "SNP, but version " + std::to_string(version);
  const int type = reader.u8();
  if (type < static_cast<int>(MsgType::Hello) || type > static_cast<int>(MsgType::Error)) {
    return "SNP, but there is no type " + std::to_string(type);
  }
  return "SNP, type " + std::to_string(type) + ", " + std::to_string(reader.u32()) + " bytes follow";
}

void meet(const std::string& who, const nk::Bytes& header) {
  // What a receiver would believe that looks at the length and at nothing else.
  const std::uint32_t length = nk::ByteReader(nk::ByteView(header).subspan(4)).u32();
  std::cout << who << "\n" << nk::hexdump(header) << "    " << judge(header)
            << ". Read as a length, the last four bytes say " << length << "\n";
}

int main() {
  meet("our hub, with the command \"red on\"", make_header(MsgType::Command, 6));
  meet("a web browser", {'G', 'E', 'T', ' ', '/', ' ', 'H', 'T'});
  meet("a hub from next year", {0x4e, 0x4b, 0x02, 0x04, 0x00, 0x06, 0x00, 0x01});
  meet("a hub with a new idea", {0x4e, 0x4b, 0x01, 0x09, 0x00, 0x00, 0x00, 0x06});
}
```

- `make_header` is the table from above, line by line. Your `ByteWriter` takes care of the byte order.
- In `judge`, each check comes right after its field has been read. What the fourth field means is only certain when the first three are good.
- `static_cast<int>(MsgType::Hello)` is 1, and the last one is 7. If you compare with the names, nobody has to know the numbers by heart.
- `meet` also shows what a receiver would see that reads nothing but a length.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m09/who_is_calling
our hub, with the command "red on"
0000  4e 4b 01 04 00 00 00 06                           |NK......|
    SNP, type 4, 6 bytes follow. Read as a length, the last four bytes say 6
a web browser
0000  47 45 54 20 2f 20 48 54                           |GET / HT|
    not SNP. Read as a length, the last four bytes say 790644820
a hub from next year
0000  4e 4b 02 04 00 06 00 01                           |NK......|
    SNP, but version 2. Read as a length, the last four bytes say 393217
a hub with a new idea
0000  4e 4b 01 09 00 00 00 06                           |NK......|
    SNP, but there is no type 9. Read as a length, the last four bytes say 6
```

Look at the web browser. The letters `/ HT`, read as a length, say 790,644,820. A receiver that believes these four bytes, and checks nothing else, would sit there and wait for 754 MiB. The browser would wait for an answer. Neither of them would ever say what is wrong.

The third caller comes from the future. Its header begins with the same magic, but what stands behind the version is arranged differently. Our program doesn't know that arrangement, but it knows that it doesn't know it. That is what the version byte is for.

> **Common mistake:** Taking magic for protection. `4e 4b` is no password. Whoever has read this page can send the two bytes. Magic is there for accidents, and not for attackers.

> **Common mistake:** Counting the header as part of the length. Some protocols do, and SNP doesn't: for `red on` the length is 6, and not 14. Either is fine, as long as both sides do the same. Lesson 13 shows what happens if they don't.

> **Pi 4B limit:** Eight bytes for each message are cheap for you. A reading every two seconds makes 43,200 headers a day, that is 346 KB. A radio that sends 12 bytes at a time would need another protocol, with one byte for everything. A header is always a decision for a certain device.

> **On the bench:** Magic is everywhere. Look at the first bytes of a compiled program, `od -A x -t x1z -N 8 build/m09/who_is_calling`, and of any PNG picture. What did the inventors write there?

## Check yourself

1. What do these eight bytes say: `4e 4b 01 05 00 00 00 00`?

<details><summary>Answer</summary>SNP, version 1, type 5, so a Ping, with a payload of 0 bytes. The next header follows right behind it.</details>

2. Write down the header for the command `green off`.

<details><summary>Answer</summary><code>4e 4b 01 04 00 00 00 09</code>. Type 4 is Command, and the text has 9 bytes with the space.</details>

3. Why does the version stand *in front of* the length, and not behind it?

<details><summary>Answer</summary>A later version may arrange everything behind it differently, the length too. A reader has to come to the version before it reads anything that may have changed.</details>

## Recap

- SNP has a header of eight bytes: magic, version, type, length. The length counts the payload only.
- Magic recognises strangers, the version recognises other editions, and the type says how to read the payload.
- Check each field before you use the next one, and check a number before you make an `enum class` of it.

The header is read. Now you open the parcel, with a pencil in your hand.
