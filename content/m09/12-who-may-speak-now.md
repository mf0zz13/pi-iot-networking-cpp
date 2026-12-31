# Who may speak now?

**Where we are.** Your decoder hands out complete, checked frames (lessons 9 to 11). But a frame can be perfect and still be wrong, because it comes at the wrong moment. In this lesson a program learns to remember where it is in the conversation.

## "Yes, on Tuesday"

The phone rings. You pick it up, and a voice says: "Yes, on Tuesday." Every word is clear. Something is wrong all the same, because nobody has asked anything yet. Ten minutes later the same sentence would have been the right answer.

Programs are no different. Whether a message is allowed depends on what has happened before.

> **Key term — protocol state:** what a program has to remember about a conversation, in order to know which messages are allowed next.

## The states of the node

In SNP the Pi is the **node**. The program that calls it is the **hub**. The node has to remember one thing only: has the hub said Hello yet?

```text
   connected
       |
       v
 +------------+   Hello / Hello      +-----------+
 | waiting    | -------------------> | ready     |--+
 | for Hello  |                      |           |  |
 +------------+                      +-----------+  |
       |                                |  ^        |
       | anything else, or              |  +--------+
       | 5 seconds are over             |  Ping / Pong
       v                                |  Command / Ack
 +------------+    anything else        |      or Error
 | hang up    | <-----------------------+
 +------------+
```

(`Ping / Pong` means: a Ping comes in, and a Pong goes out.)

The picture is about what the *hub* may send. The node has its rules as well. Before the hub's Hello it sends nothing. After its own Hello it sends Telemetry whenever a reading is due, and one answer for each request.

Why a Hello at all? It shows that the other side speaks SNP before the node sends anything. And both sides have a name then that they can write into their logs.

## Three kinds of wrong

When something is wrong, there are three levels. They call for different answers:

| Level | Example | Is the stream still readable? | Answer |
|---|---|---|---|
| frame | wrong magic, length too large | no | hang up |
| conversation | a Command before the Hello | yes, but the partner doesn't keep to the rules | hang up |
| content | the command `purple on` | yes, and all rules were kept | an Error frame, and go on |

In the second line only the state decides. The same `red on`, byte for byte, gets an Ack after the Hello. Before it, the node hangs up, and no LED goes on. With the Hello it is the other way round: the first one is expected, and a second one ends the call.

The third line is the one that people get wrong. A typing mistake is no reason to end a conversation. The frame was good, you know where the next one begins, and the hub learns more from an answer than from silence.

## See it in C++

You write the node's side in the lab. Here is the **hub's** side, `demos/hub_conversation.cpp`. There are no sockets and no bytes in it, only the rules. They are easier to see that way, and easier to test.

This hub is stricter with itself than SNP is. It waits for the node's Hello, and then for each answer, before it sends the next command. That is its own choice, and it keeps the program simple. The hub of the lab does the same.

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

  // Our own choice: SNP would also allow several commands before the first answer.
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

- The state is **one** variable with three named values. Two or three `bool`s could do it as well, but then there would be combinations that mean nothing.
- With an `enum class` and warnings switched on, the compiler tells you if a `switch` has forgotten one of the values.
- `received` asks for the state first, and then for the type. The first `if` deals with everything that can happen before the Hello, and it leaves the function in both cases.
- Telemetry returns early and changes nothing. It is no answer to anything.
- `command_sent` throws a `std::logic_error`, and not a `ParseError`. SNP allows a second command before the answer. This hub has decided against it, so here it would be a mistake in our own program (lesson 8).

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

Look at the fourth line. The hub has sent a command and is waiting. What comes first is a temperature, because the node sends one every two seconds, whatever else is going on. The state stays `WaitingForReply`. A hub that takes "the next frame after my command" for the answer would take 21 degrees for an Ack. On your desk that happens once a week.

The last line shows the opposite: an Ack with a perfect frame, and nobody has asked.

```visual
file: who-may-speak.html
caption: Three hubs call the node. Watch the state of the node at the moment when a message arrives.
text: At the top is the hub with its state and what it has received last. In the middle is the connection. At the bottom is the node, your Pi, with its state, what it has received last, and the red LED. At the start the hub is WaitingForHello, and the node is "waiting for Hello". You choose what the hub does.
  Hello, then red on, step 1: the hub's Hello arrives, and the node is "ready". Step 2: the node's Hello arrives, and the hub is Idle.
  Step 3: the command "red on" goes to the node, and a Telemetry frame comes the other way at the same time. The LED goes on. The hub has received something, but no answer, so it is WaitingForReply.
  Step 4: the Ack arrives, and the hub is Idle again.
  Red on at once, step 1: the same command arrives while the node is still "waiting for Hello". Step 2: the node hangs up without a word, and the LED stays off.
  Hello twice, steps 1 and 2: the two Hellos, as above. Step 3: the hub says Hello once more, but now the node is "ready". Step 4: the node hangs up.
  So the same command is right in one state and ends the call in the other, and with the Hello it is the other way round. The picture is a simulation.
```

## A hub that doesn't wait

Must a hub wait for the node's Hello before it sends a command? No. Its *own* Hello has to come first, and TCP keeps the order. We tried both with the node of the lab. This is what the two hubs sent and received:

```text
 waits for each answer     sends both at once
 --> Hello                 --> Hello, Command red on
 <-- Hello                 <-- Hello
 --> Command red on        <-- Ack
 <-- Telemetry             <-- Telemetry
 <-- Ack
```

On the left, the node sent its first reading right after its Hello, before it received again. On the right it found both frames in one receive, answered both, and only then sent the reading. Both conversations keep to the rules. So a hub may not count on the first Telemetry coming before the first answer, nor on the opposite.

## A state with a clock

"Waiting for Hello" has a weakness. A visitor who never says anything stays there for ever, and your node serves one hub at a time. You know the remedy from module 08, a time limit. And you know the visitor who got round it, by saying a little every three seconds (lesson 11 there).

For this state there is a better clock. The node doesn't measure the pauses. It sets a **deadline** when it begins to serve the hub, right after `tcp_accept`: in five seconds the Hello has to be here, *completely*. Whoever sends one byte a second has about five bytes by then, and is thrown out all the same.

The clock can't begin earlier. A hub that calls while another one is being served waits in the queue. Its `connect` has succeeded (module 08, lesson 3), but the node doesn't know about it yet.

> **Key term — deadline:** a point in time by which something has to be finished. A pause limit begins anew with each sign of life. A deadline doesn't.

Why not a deadline for the whole conversation? Because an honest hub may stay for hours, to collect temperatures. The state says which clock fits. That has a price: after its Hello, a hub can also stop in the middle of a frame and stay. It costs the node a limited amount of memory (lesson 8), and its only place.

> **Common mistake:** Setting the state before the check: `ready = true; if (type != Hello) throw …`. The exception does come. But whoever catches it and goes on using the object has one that believes the Hello has happened.

> **Pi 4B limit:** The node sends "about every two seconds", and it means "about". Linux on your Pi is no real-time system (module 03). A reading may come late by a few milliseconds, or by more if the Pi is busy. A hub that hangs up after 2.001 seconds would be a mistake in the hub.

> **On the bench:** In the demo, let the hub send its command *before* it has received the Hello. Which exception comes, and whose rule was broken: one of SNP, or one that this hub has made for itself?

## Check yourself

1. A hub sends Hello and, without waiting for the answer, `red on`. Is that allowed?

<details><summary>Answer</summary>Yes. The Hello comes first, and TCP keeps the order. The node may find both frames in one receive. That is why it calls <code>next()</code> until nullopt. The Ack may then come before the first Telemetry.</details>

2. After the Hello, the hub sends a perfect Telemetry frame to the node. What does the node do?

<details><summary>Answer</summary>It hangs up. Only the node sends Telemetry. That is level two: a good frame that breaks the rules of the conversation.</details>

3. The connection breaks, and the hub calls again. In which state is the node?

<details><summary>Answer</summary>In "waiting for Hello". The state belongs to the conversation, and not to the partner. For each connection there is a new decoder, too, with an empty table.</details>

## Recap

- State is what you have to remember in order to judge the next message. Keep it in one variable with named values.
- A broken frame or a broken rule ends the conversation. A command that nobody knows gets an answer.
- A state in which you wait for somebody needs a clock. Here it is a deadline.

These rules are in your head now, and in ours. The next person who writes a hub has neither.
