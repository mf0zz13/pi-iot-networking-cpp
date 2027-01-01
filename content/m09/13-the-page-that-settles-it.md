# The page that settles it

**Where we are.** You have frames, limits, states and answers (lessons 6 to 12). Now somebody else wants to write a hub, in Python, without ever seeing your C++. What do you give them? This lesson is about the page that belongs to every protocol. It contains the one for SNP. In the lab it is your contract.

## Two people, one sentence

Anna and Ben both read this sentence: "length, u32: the length of the message". Anna thinks that the message is everything, header and all. Ben thinks that it is the content. Both write their program and test it carefully, each against themselves.

`demos/two_readers.cpp` lets each of them read their own frames, and then lets Ben read Anna's:

```cpp
// Two people have read the same page. It says: "length, u32: the length of the message".
// Anna counts the header, Ben does not. Each of them has tested their own program.
#include <cstdint>
#include <iostream>
#include <string>
#include <string_view>

#include "nk/bytes.hpp"

constexpr std::size_t header_size = 8;

nk::Bytes two_commands(bool header_counts) {
  nk::ByteWriter out;
  for (const std::string_view text : {"red on", "green on"}) {
    const std::size_t length = text.size() + (header_counts ? header_size : 0);
    out.u16(0x4E4B).u8(1).u8(4).u32(static_cast<std::uint32_t>(length)).text(text);
  }
  return out.take();
}

void read(const std::string& who, nk::ByteView stream, bool header_counts) {
  std::cout << who << "\n";
  nk::ByteReader reader(stream);
  try {
    while (reader.remaining() > 0) {
      if (reader.u16() != 0x4E4B) throw nk::ParseError("wrong magic");
      reader.bytes(2);   // version and type
      const std::uint32_t length = reader.u32();
      const nk::ByteView payload = reader.bytes(length - (header_counts ? header_size : 0));
      std::cout << "  a command of " << payload.size() << " bytes\n" << nk::hexdump(payload);
    }
  } catch (const nk::ParseError& problem) {
    std::cout << "  refused: " << problem.what() << "\n";
  }
}

int main() {
  read("Anna reads Anna", two_commands(true), true);
  read("Ben reads Ben", two_commands(false), false);
  read("Ben reads Anna", two_commands(true), false);
}
```

- `header_counts` is the whole disagreement, a single `bool`.
- `read` is no streaming decoder. All bytes are there.
- `length - header_size` would wrap round for a hostile length. For this demo that is good enough. In your decoder it wouldn't be.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m09/two_readers
Anna reads Anna
  a command of 6 bytes
0000  72 65 64 20 6f 6e                                 |red on|
  a command of 8 bytes
0000  67 72 65 65 6e 20 6f 6e                           |green on|
Ben reads Ben
  a command of 6 bytes
0000  72 65 64 20 6f 6e                                 |red on|
  a command of 8 bytes
0000  67 72 65 65 6e 20 6f 6e                           |green on|
Ben reads Anna
  a command of 14 bytes
0000  72 65 64 20 6f 6e 4e 4b  01 04 00 00 00 10        |red onNK......|
  refused: wrong magic
```

Both programs are right, each by its own reading. Both tests are green. And together they don't work: Ben gets a command of 14 bytes, `red on` with the header of the next frame on its tail.

Nobody made a mistake in C++. The mistake is in the sentence.

> **Key term — protocol specification:** the text that settles what is sent, who may send it when, and what happens if somebody doesn't keep to it. Two programs that follow it understand each other, even if their authors have never met.

A good test for such a page: could somebody write the other side with nothing else in their hands? Wherever they would have to ask, two people will decide differently.

---

## SNP, version 1

**Purpose.** A *node* (a small device with a sensor and three LEDs) reports readings to a *hub* and obeys its commands, over one TCP connection. The node listens, by default on port 7009. The hub connects. The node serves one hub at a time.

**Frame.** All numbers are big-endian. Frames follow each other without gaps.

| Offset | Size | Field | Value |
|---|---|---|---|
| 0 | 2 | magic | `4E 4B` |
| 2 | 1 | version | 1 |
| 3 | 1 | type | 1 to 7, see below |
| 4 | 4 | length | bytes of payload, 0 to 65536. The header doesn't count |
| 8 | length | payload | depends on the type |

**Types**

| Type | Name | Sent by | Payload |
|---|---|---|---|
| 1 | Hello | both | the sender's name, text |
| 2 | Ack | node | empty |
| 3 | Telemetry | node | a reading, see below |
| 4 | Command | hub | a command, text |
| 5 | Ping | hub | any bytes |
| 6 | Pong | node | the same bytes as in the Ping |
| 7 | Error | node | the reason, text |

Text is UTF-8, without an end mark or a newline. That is a rule for the sender. The receiver doesn't have to check it, and doesn't hang up because of it: a Hello counts whatever name it carries, and a Command with a text that isn't in the list below gets an Error. Whoever prints a text from outside has to expect any bytes in it.

**Telemetry payload**

| Offset | Size | Field |
|---|---|---|
| 0 | 8 | time, unsigned, milliseconds since 1970-01-01 UTC |
| 8 | 4 | value in thousandths of °C, two's complement |
| 12 | rest | name of the metric, text |

The node may have no correct time after a start. The hub must not rely on the time field alone.

**Commands.** `red`, `yellow` or `green`, one space, `on` or `off`. Lower case, exactly like that.

**Conversation**

1. The hub speaks first, and its first message is Hello. The node sends nothing before that, and answers with Hello. The hub needn't wait for this answer: Commands and Pings may follow its own Hello at once.
2. After its Hello the node sends a first Telemetry, and then one about every 2 seconds.
3. The node answers every Command with Ack (done) or with Error (nothing was changed), and every Ping with Pong. Answers come in the order of the requests.
4. Telemetry can arrive at any time after the node's Hello, also between a request and its answer. The first one may come before or after the first answer.
5. Any other message from the hub, including a second Hello, breaks the rules. The same holds for the node: after its Hello it sends only Telemetry, and one answer for each request.
6. When the connection ends, the node switches all LEDs off.

**Errors.** After a frame with a wrong magic, version, type or length, or a message that breaks the rules of the conversation, the receiver closes the connection. It doesn't look for the next frame, and it sends nothing about it. An unknown command is no such error; see rule 3.

**Limits.** Payload: 65536 bytes. The hub's Hello must be complete 5 seconds after the node has begun to serve the connection. A hub that waits in the queue behind another one hasn't used up any of this time. The node also hangs up if it wants to send, and for 5 seconds the connection takes not one byte.

**Security.** SNP has no password and no encryption. Use it only inside a network that you trust.

**Example.** The command `red on`:

```text
4e 4b 01 04 00 00 00 06 72 65 64 20 6f 6e
magic |v |t | length=6 | r  e  d     o  n
```

---

## Why it says what it says

- **The node listens, and the hub calls.** In module 07 the Pi called the laptop, and devices on the internet usually do it that way. Here the node is always on, and the hub is a program that you start when you need it. Whoever calls speaks first. The price: a router with NAT keeps calls from the internet out (module 06), so this works in your own network only.
- **Unknown types are refused.** The length would allow you to skip them, and some protocols do that, so that old programs can live with new messages. We want to notice mistakes early. The price: a new type needs version 2, and all devices have to learn it.
- **Rule 6 gives the LEDs a known state.** Whoever switched them on is gone. A device shouldn't go on doing something that nobody controls any more. For three LEDs that is right. A freezer should do the opposite, and go on cooling. So the page has to say it.
- **The second limit is about a full pipe, and not about reading.** A hub that stops reading isn't noticed for a long time, because its kernel goes on accepting for it (module 07, lesson 10). We tried it with both ends on one machine, and sent Telemetry frames without a pause: 88,248 went in before the kernel refused. With one reading every two seconds, that many take days. Only then would the 5 seconds begin.
- **The paragraph on security is honest.** Magic and Hello keep out accidents. Whoever reaches the port can switch your LEDs. Encryption comes in module 16.

> **Common mistake:** Describing only what happens when all goes well. Most quarrels between two programs are about the rest: an empty payload, the largest length, the order of the answers, and who hangs up after a mistake. About half of the page above is about such things.

> **Pi 4B limit:** Two sentences on the page exist only because of your board. It has no clock with a battery, so the time isn't reliable. And it serves one hub at a time, because its server is still the simple one from module 08.

> **On the bench:** Write down the bytes for `green on` with a pencil, header included, from the page alone. In the lab you send them to your node by hand.

## Check yourself

1. Your friend's hub sends `RED ON` and gets an Error. Who is right?

<details><summary>Answer</summary>The node. The page says lower case. Without that sentence both would have a point.</details>

2. You want to add an eighth type, for lines of a log. May nodes that are already out there ignore it?

<details><summary>Answer</summary>No. By this page they hang up, because an unknown type is a wrong header. So a new type needs a new version.</details>

3. Is a Ping with 65,536 bytes allowed, and what has to come back?

<details><summary>Answer</summary>Yes, the limit is included: "0 to 65536". The Pong carries the same 65,536 bytes.</details>

## Recap

- Two programs that follow the same page understand each other. Two that follow the same *idea* don't.
- A specification says what is sent, who may send it and when, what the limits are, and what follows a mistake.
- Write down the reasons as well. Whoever wants to change something needs them.

Now you have everything for the lab. In the tutorial we first design a smaller protocol together, for something that you can see: patterns of light.
