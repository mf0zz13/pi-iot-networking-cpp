# Packets by hand: the MQTT format

**Where we are.** You have a broker, and `mosquitto_pub` can talk to it. In module 09 you designed a frame with a fixed header of 8 bytes and learned to cut frames out of a TCP stream. MQTT solves the same problem with other choices. When you know them, you can write a client. First we write one packet by hand.

## An envelope with an elastic label

An MQTT message on the wire is called a **control packet**. It starts with a tiny envelope: one byte that says what is inside, then the length of the rest. The surprise is the length. It is elastic: short packets need one byte for it, long ones up to four.

```text
 byte 1             bytes 2 to 5       then
+--------+--------+------------------+----------------+
| type   | flags  | remaining length | body           |
| 4 bits | 4 bits | 1 to 4 bytes     | that many bytes|
+--------+--------+------------------+----------------+
```

This is version 3.1.1, the one we use in this course. It is old enough that every broker speaks it. Version 5 exists and adds features that we do not need.

| Type | Name | Sent by | Flags | Meaning |
|---|---|---|---|---|
| 1 | CONNECT | client | 0 | here I am |
| 2 | CONNACK | broker | 0 | welcome, or a reason why not |
| 3 | PUBLISH | both | see below | one message |
| 4 | PUBACK | both | 0 | message received (lesson 3) |
| 8 | SUBSCRIBE | client | 2 | send me these topics |
| 9 | SUBACK | broker | 0 | agreed, or refused |
| 12 | PINGREQ | client | 0 | are you there? (lesson 4) |
| 13 | PINGRESP | broker | 0 | yes |
| 14 | DISCONNECT | client | 0 | goodbye |

So a CONNECT starts with `10`, a PINGREQ with `c0`, and a SUBSCRIBE with `82`. That 2 has no meaning. The standard says that it must be there, and a broker hangs up if it is not.

## The remaining length

It counts the bytes **after** itself. Each length byte carries 7 bits of the number, and its top bit says "another byte follows". The lowest 7 bits come first.

Take 321. In steps of 128, because 7 bits can hold 128 values:

```text
321 / 128 = 2, remainder 65

first byte:   65 = 0x41, more follows -> 0xC1
second byte:   2 = 0x02, the last one -> 0x02
```

On the wire: `c1 02`. The receiver goes the other way. It removes the top bit from each byte and shifts it into place:

```text
0xC1 & 0x7F = 65          65 << 0 =  65
0x02 & 0x7F =  2           2 << 7 = 256
                                  -----
                                    321
```

A third byte would be shifted by 14, a fourth by 21. After four bytes it is over:

| Length bytes | Largest length |
|---|---|
| 1 | 127 |
| 2 | 16,383 |
| 3 | 2,097,151 |
| 4 | 268,435,455 (about 256 MB) |

> **Key term — variable-length integer:** a number that uses as many bytes as it needs. Small values, which are the common ones, stay small on the wire.

Notice that this part is **not** big-endian. Everywhere else in MQTT, a 16-bit number has its high byte first, as you know it from module 04.

> **Common mistake:** Reading length bytes until the top bit is 0, without counting them. A hostile peer sends `ff ff ff ff ff …` and your shift runs past the end of the integer. If the fourth byte still says "more follows", the stream is broken. Say so without waiting for a fifth.

> **Pi 4B limit:** The format allows a packet of 256 MB. On a Pi with 2 GB, eight such packets fill the memory. Our decoder refuses anything above 1 MiB, and it does so as soon as it has read the length, before the body arrives.

## What is in the bodies

Texts have their length in front, in two bytes. The text `MQTT` becomes `00 04 4d 51 54 54`.

Four words in the tables below are explained later. For now they are only fields that must be in the right place:

| Word | In one line | Lesson |
|---|---|---|
| QoS | quality of service: does the sender want a receipt? 0 is no, 1 is yes | 3 |
| retain | the broker should keep this message | 4 |
| will | a message that the broker publishes if the client vanishes | 4 |
| keep-alive | how long the client may be silent | 4 |

**CONNECT** introduces the client. Some fields are optional, and one byte of flags announces them:

| Field | Size | Present |
|---|---|---|
| the text `MQTT` | 2 + 4 | always |
| version: 4 stands for 3.1.1 | 1 | always |
| flags | 1 | always |
| keep-alive in seconds | 2 | always |
| client id | 2 + length | always |
| will topic, then will payload | each 2 + length | with flag `04` |
| user name | 2 + length | with flag `80` |
| password | 2 + length | with flag `40` |

```text
CONNECT flags
 bit    7     6     5     4   3   2     1      0
      +-----+-----+-----+-------+-----+-------+---+
      |user |pass-|will |will   |there|clean  | 0 |
      |name |word |ret. |QoS    |is a |session|   |
      |     |     |     |       |will |       |   |
      +-----+-----+-----+-------+-----+-------+---+
        80    40    20   18: two  04     02
```

The will belongs to lesson 4. "Clean session" asks the broker to forget what it knew about this client id. We always set it. Every client id must be unique: when a second client connects with the same one, the broker throws out the first.

**CONNACK** has a body of two bytes. The second one is the verdict: 0 is yes, 4 is a wrong user name or password, 5 is "not authorised".

**PUBLISH** carries the topic with its length, then a packet id **only if the QoS is 1** (lesson 3), then the payload. The payload has no length of its own. It is everything that is left. Its flags in the first byte are: bit 0 for "retain", bits 1 and 2 for the QoS, and bit 3 for "DUP", which marks a repeated message (lesson 3).

**SUBSCRIBE** carries a packet id, the filter with its length, and one byte with the QoS we want.

## See it in C++

`demos/raw_publish.cpp` writes three packets byte by byte. It uses your `nk/tcp.hpp` and nothing that knows MQTT.

```cpp
// Publishes one message with bytes written out by hand. No MQTT library, not even ours.
//   raw_publish [PORT]        default: 1883, the mosquitto on this Pi
#include <chrono>
#include <cstdint>
#include <iostream>
#include <span>
#include <string>

#include "nk/bytes.hpp"
#include "nk/tcp.hpp"

int main(int argc, char** argv) {
  const nk::Bytes connect{
      0x10, 15,                         // CONNECT, 15 more bytes
      0, 4, 'M', 'Q', 'T', 'T',         // the protocol's name, with its length in front
      4,                                // 4 means version 3.1.1
      0x02,                             // flags: start with a clean session
      0, 60,                            // keep-alive: 60 seconds
      0, 3, 'r', 'a', 'w'};             // client id
  const nk::Bytes publish{
      0x30, 13,                         // PUBLISH with QoS 0, 13 more bytes
      0, 6, 'd', 'e', 'm', 'o', '/', 'a',   // topic
      'h', 'e', 'l', 'l', 'o'};         // payload: whatever is left, so it needs no length
  const nk::Bytes disconnect{0xE0, 0};  // nothing to add

  try {
    const auto port = static_cast<std::uint16_t>(argc > 1 ? std::stoi(argv[1]) : 1883);
    const nk::UniqueFd fd = nk::tcp_connect("localhost", port);
    nk::set_io_timeout(fd.get(), std::chrono::seconds(3));

    nk::send_all(fd.get(), connect);
    std::cout << "sent CONNECT\n" << nk::hexdump(connect);

    // The answer, CONNACK, always has 4 bytes. TCP may still deliver them in pieces.
    nk::Bytes answer(4);
    std::size_t have = 0;
    while (have < answer.size()) {
      const std::size_t got = nk::recv_some(fd.get(), std::span(answer).subspan(have));
      if (got == 0) throw std::runtime_error("the broker hung up");
      have += got;
    }
    std::cout << "received\n" << nk::hexdump(answer);
    if (answer[0] != 0x20 || answer[3] != 0) throw std::runtime_error("the broker said no");

    nk::send_all(fd.get(), publish);
    std::cout << "sent PUBLISH\n" << nk::hexdump(publish);
    nk::send_all(fd.get(), disconnect);
  } catch (const std::exception& problem) {
    std::cerr << "raw_publish: " << problem.what() << "\n";
    return 1;
  }
}
```

- `connect` and `publish` follow the tables above, field by field. The two lengths, 15 and 13, are counted by hand. In the lab, code does that.
- We wait for CONNACK before we publish. The verdict is in the fourth byte.
- A fixed read of 4 bytes works here because we know what must come next. A real client cannot know: a message for it may arrive at any time. That is why the lab needs a streaming decoder.

## Run it

First window: `mosquitto_sub -t 'demo/#' -v`. Second window:

```text
pi@sentinel:~/course/code $ ./build/m17/raw_publish
sent CONNECT
0000  10 0f 00 04 4d 51 54 54  04 02 00 3c 00 03 72 61  |....MQTT...<..ra|
0010  77                                                |w|
received
0000  20 02 00 00                                       | ...|
sent PUBLISH
0000  30 0d 00 06 64 65 6d 6f  2f 61 68 65 6c 6c 6f     |0...demo/ahello|
```

And the first window prints `demo/a hello`. A program that you did not write has understood your bytes. That is what a standard is for.

> **On the bench:** Change the payload to the temperature your TMP102 shows, and correct the length. Then get the length wrong by one on purpose, too long and too short, and watch what `mosquitto_sub` prints. The broker's log, `sudo tail /var/log/mosquitto/mosquitto.log`, tells its side of the story.

## Check yourself

1. A packet starts with `30 80 01`. How long is its body?

<details><summary>Answer</summary><code>80</code> brings 0 and says "more follows". <code>01</code> brings 1, shifted by 7. That makes 128 bytes.</details>

2. How do you find the end of a PUBLISH payload?

<details><summary>Answer</summary>It ends where the packet ends. Take the remaining length and subtract the topic with its two length bytes and, for QoS 1, the packet id.</details>

3. A client sends the CONNECT flags `C2`. What is in the packet after the client id?

<details><summary>Answer</summary><code>C2</code> is 80 + 40 + 02: user name, password, clean session. So the user name follows, then the password. There is no will.</details>

## Recap

- A packet is one byte of type and flags, a remaining length of 1 to 4 bytes, and a body.
- Length bytes carry 7 bits each, the lowest first. More than four of them is an error.
- CONNECT announces its optional fields in a flags byte. A PUBLISH payload is whatever remains.

Our message went out and nobody confirmed it. If the Wi-Fi had failed at that moment, we would never know. The next lesson is about certainty, and what it costs.
