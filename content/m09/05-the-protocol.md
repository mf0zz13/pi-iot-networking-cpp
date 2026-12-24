# The protocol on one page: rules, states and documentation

**Where we are.** You can mark messages (lesson 3) and defend the decoder (lesson 4). But two programs that exchange perfect frames can still misunderstand each other. This lesson adds the rules of the conversation, and writes everything down so that another programmer could join in.

## A phone call has rules, too

When you call someone, they say hello, you say who you are, and then you get to business. If the first thing you hear is "yes, on Tuesday", you know that something is wrong. The words are fine. They came at the wrong moment.

Protocols are like that. The same message can be correct now and a broken rule later.

> **Key term — protocol state:** what a program must remember about a conversation in order to know which messages are allowed next.

## The node's states

The Pi is called the **node**. The program that talks to it is the **hub**. The node needs to remember one thing: has the hub said Hello?

```text
  connected
      |
      v
 +------------+  Hello / answer Hello   +-----------+
 | waiting    | ----------------------> | ready     |--+
 | for Hello  |                         |           |  |
 +------------+                         +-----------+  |
      |                                   |   ^        |
      | anything else, or                 |   +--------+
      | 5 seconds without Hello           |  Ping / Pong
      v                                   |  Command / Ack
 +------------+   anything else           |     or Error
 | hang up    | <-------------------------+
 +------------+
```

Why have a Hello at all? It proves that the other side speaks SNP before the node sends anything. And it gives both sides a name to show in their messages.

## Three kinds of "wrong"

A good specification says what happens when something is wrong. There are three levels, and they need different reactions.

| Level | Example | Is the stream still readable? | Reaction |
|---|---|---|---|
| Framing | wrong magic, length too large | no | hang up |
| Conversation | Command before Hello | yes, but the peer does not follow the rules | hang up |
| Application | the command `purple on` | yes, and the rules were followed | answer Error, go on |

The third row is easy to get wrong. A typing mistake is no reason to end the connection. The frame was fine, we know where the next one starts, and the hub learns more from an answer than from silence.

## The specification

This is the page you would hand to another programmer. They could write a hub in Python or a node on a different board without ever seeing our C++. If a question is not answered here, two people will answer it differently.

---

### SNP, version 1

**Purpose.** A *node* (a small device with a sensor and three LEDs) reports readings to a *hub* and obeys its commands, over one TCP connection. The node listens, by default on port 7009. The hub connects. The node serves one hub at a time.

**Frame.** All numbers are big-endian. Frames follow each other without gaps.

| Offset | Size | Field | Value |
|---|---|---|---|
| 0 | 2 | magic | `4E 4B` |
| 2 | 1 | version | 1 |
| 3 | 1 | type | 1 to 7, see below |
| 4 | 4 | length | payload bytes, 0 to 65536 |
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

Text is UTF-8, without an end mark or a newline.

**Telemetry payload**

| Offset | Size | Field |
|---|---|---|
| 0 | 8 | time, unsigned, milliseconds since 1970-01-01 UTC |
| 8 | 4 | value in thousandths of °C, two's complement |
| 12 | rest | name of the metric, text |

The node may have no correct time after a start. The hub must not rely on the time field alone.

**Commands.** `red`, `yellow` or `green`, one space, `on` or `off`. Lower case, exactly like that.

**Conversation**

1. The hub sends Hello first. The node answers with Hello. Before that, nothing else is allowed.
2. Then the node sends Telemetry at once, and again about every 2 seconds.
3. The node answers every Command with Ack (done) or with Error (nothing was changed), and every Ping with Pong. Answers come in the order of the requests.
4. Telemetry can arrive at any time after Hello, also between a request and its answer.
5. Any other message from the hub, including a second Hello, breaks the rules.
6. When the connection ends, the node switches all LEDs off.

**Errors.** After a frame with a wrong magic, version, type or length, or a message that breaks the rules, the receiver closes the connection. It does not try to find the next frame. An unknown command is no such error; see rule 3.

**Limits.** Payload: 65536 bytes. The hub's Hello must be complete 5 seconds after connecting. The node hangs up if the hub accepts no data for 5 seconds.

**Security.** SNP has no password and no encryption. Use it only inside a network you trust.

**Example.** The command `red on`:

```text
4e 4b 01 04 00 00 00 06 72 65 64 20 6f 6e
magic |v |t | length=6 | r  e  d     o  n
```

---

## What the page decides, and why

- **The node listens and the hub calls.** In module 07 the Pi called the laptop, and devices on the internet usually do it that way. Here the node is the one that is always on, and the hub is a program that you start on a laptop when you need it. So the hub calls, and whoever calls speaks first. The price: a router with NAT (module 06) keeps out calls from the internet, so this works only inside your own network.
- **Unknown types are refused.** The length would let us skip them, and some protocols do that so that old programs can live with new messages. We prefer to notice mistakes early. The price: a new type needs version 2.
- **Rule 6 puts the LEDs into a known state.** When the connection ends, all three go dark, whatever the last command was. The one who switched them on is gone. A device should not keep doing something that nobody controls any more. This is a decision for our three LEDs. A freezer should do the opposite and keep cooling.
- **The security paragraph is honest.** Magic and Hello keep out accidents only. Anybody who can reach the port can switch your LEDs. Encryption comes in module 16.

> **Common mistake:** Describing only the good case. Most arguments between two implementations are about the rest: empty payloads, limits, order, and what to do after an error.

## See it in C++

You write the node's side in the lab. Here is the **hub's** side, which has a trap in rule 4. No sockets and no bytes: the rules are easier to see, and to test, without them.

```cpp
// The hub's side of an SNP conversation, reduced to its rules. No sockets, no bytes:
// we play a list of incoming messages and watch the state change.
#include <iostream>
#include <stdexcept>
#include <string>

#include "nk/bytes.hpp"

enum class MsgType { Hello = 1, Ack, Telemetry, Command, Ping, Pong, Error };

enum class HubState { WaitingForHello, Idle, WaitingForReply };

const char* name(HubState state) {
  switch (state) {
    case HubState::WaitingForHello: return "WaitingForHello";
    case HubState::Idle: return "Idle";
    case HubState::WaitingForReply: return "WaitingForReply";
  }
  return "?";
}

class HubSession {
 public:
  HubState state() const { return state_; }

  void command_sent() {
    if (state_ != HubState::Idle) throw std::logic_error("one command at a time");
    state_ = HubState::WaitingForReply;
  }

  // The same message can be fine in one state and a broken rule in another.
  void received(MsgType type) {
    if (state_ == HubState::WaitingForHello) {
      if (type != MsgType::Hello) throw nk::ParseError("expected Hello first");
      state_ = HubState::Idle;
      return;
    }
    if (type == MsgType::Telemetry) return;   // welcome at any time, changes nothing
    const bool reply = type == MsgType::Ack || type == MsgType::Error;
    if (reply && state_ == HubState::WaitingForReply) {
      state_ = HubState::Idle;
      return;
    }
    throw nk::ParseError("message does not fit the conversation");
  }

 private:
  HubState state_ = HubState::WaitingForHello;
};

int main() {
  HubSession hub;
  const auto receive = [&hub](const std::string& label, MsgType type) {
    try {
      hub.received(type);
      std::cout << "received " << label << " -> " << name(hub.state()) << "\n";
    } catch (const nk::ParseError& problem) {
      std::cout << "received " << label << " -> close: " << problem.what() << "\n";
    }
  };

  receive("Hello    ", MsgType::Hello);
  receive("Telemetry", MsgType::Telemetry);
  hub.command_sent();
  std::cout << "sent     Command   -> " << name(hub.state()) << "\n";
  receive("Telemetry", MsgType::Telemetry);   // not the reply!
  receive("Ack      ", MsgType::Ack);
  receive("Ack      ", MsgType::Ack);         // nobody asked
}
```

- The state is one variable with three named values. An `enum class` makes a forgotten case visible: with warnings on, the compiler tells you if a `switch` over it leaves out a value.
- `received` begins with the state and then looks at the type. The first `if` deals with everything that can happen before Hello, and leaves.
- Telemetry returns early and leaves the state alone. It is not an answer.
- `command_sent` throws `std::logic_error` and not `ParseError`. A second command would be a bug in our own program, and not bad input.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m09/hub_conversation
received Hello     -> Idle
received Telemetry -> Idle
sent     Command   -> WaitingForReply
received Telemetry -> WaitingForReply
received Ack       -> Idle
received Ack       -> close: message does not fit the conversation
```

Look at the fourth line. A hub that treats "the next frame after my command" as the answer would take a temperature for an Ack. On your desk that happens only now and then, when both cross on the wire. The last line shows the other direction: an Ack that is perfectly framed, and still wrong, because nobody asked.

> **Pi 4B limit:** Rule 2 says "about every 2 seconds". Linux on the Pi is not a real-time system. A reading can be late by a few milliseconds, or more under load. A specification that promises exactly 2.000 seconds would be broken on the first day.

> **On the bench:** Hand decoding goes both ways. With the page above, write the bytes for `green off` on paper. You will send them from the command line in the lab.

## Check yourself

1. A hub sends Hello and, without waiting for the answer, `red on`. Is this allowed?

<details><summary>Answer</summary>Yes. Rule 1 asks that the hub's Hello comes first, and it does. TCP keeps the order. The node may find both frames in one receive, which is why it must call <code>next()</code> in a loop.</details>

2. The node gets a well-formed Telemetry frame from the hub. What does it do?

<details><summary>Answer</summary>It hangs up. Only the node sends Telemetry, so this breaks rule 5.</details>

3. Your friend's hub sends `RED ON` and gets an Error. Who is right?

<details><summary>Answer</summary>The node. The page says lower case. Without that sentence, both would have a point.</details>

## Recap

- State decides which messages are allowed now. Keep it in one variable with named values.
- A broken frame or a broken rule ends the connection. An unknown command gets an answer.
- A specification covers limits, errors and order, not only the layout.

You have everything for the lab. First comes a rehearsal: in the tutorial we design a smaller protocol together and play light patterns with it.
