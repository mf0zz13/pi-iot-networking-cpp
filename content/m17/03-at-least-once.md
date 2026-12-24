# At least once: QoS, packet ids and doubles

**Where we are.** In lesson 2 you published a message and hung up. `send_all` returned without an error, and from module 07 you know how little that says: the bytes are in the Pi's kernel. Perhaps they never reached the broker. For a temperature every five seconds, who cares? For "the freezer is at +4 °C", somebody does.

## The postcard and the registered letter

You drop a postcard into the box and forget about it. For a registered letter you get a receipt, and you keep a copy until the receipt is there. MQTT calls these two grades **quality of service**, QoS:

| | QoS 0 | QoS 1 |
|---|---|---|
| Name in the standard | at most once | at least once |
| Packets | PUBLISH | PUBLISH, then PUBACK back |
| If the connection breaks | the message may be lost | the sender may send it again |
| Can it arrive twice? | no | **yes** |
| Good for | values that are replaced soon | alarms, commands, logs |

There is also a QoS 2, "exactly once". It needs four packets for each message and memory on both sides. Many devices and some hosted brokers leave it out, and so do we. You will see below that a well-chosen message makes it unnecessary.

## The receipt needs a number

A client may have several messages under way at once. The receipt has to say which one it is for. So every QoS 1 PUBLISH carries a **packet id**, a 16-bit number that the sender chooses:

```text
 client                                broker
   |--- PUBLISH id=7 "4.1" ------------->|
   |--- PUBLISH id=8 "4.3" ------------->|
   |<-- PUBACK  id=7 --------------------|
   |<-- PUBACK  id=8 --------------------|
```

Three rules:

- 0 is not a valid id. After 65535 comes 1.
- An id that still waits for its receipt must not be given to another message.
- The two directions count separately. Your id 7 has nothing to do with a message 7 that the broker sends you.

SUBSCRIBE carries an id too, and SUBACK repeats it.

## QoS works per leg

A message makes two trips: from the publisher to the broker, and from the broker to each subscriber. Each trip has its own receipt.

```text
 sensor ---- QoS 1 ----> broker ---- QoS 0 ----> phone
                              \----- QoS 1 ----> logbook
```

The publisher chooses the QoS of the first leg. The subscriber names the highest QoS it wants for the second, and the broker uses the lower of the two. So a PUBACK tells the publisher that the **broker** has the message. It says nothing about readers. There may be none.

When a client subscribes, the broker's SUBACK holds the granted QoS, 0 or 1, or `80` for "refused".

## When do you confirm?

You receive a command with QoS 1. You must do two things: obey it, and send the PUBACK. Which comes first?

| Order | The program crashes in between |
|---|---|
| confirm, then obey | the broker thinks it is done; the command is lost |
| obey, then confirm | the broker has no receipt; it may deliver again |

The first order can lose a message, so it is "at most once" under a wrong name. The second can double it, if the broker still knows the message (more on that below). "At least once" therefore means: **confirm after the work is done**. Our `MqttClient` calls your handler first and sends the PUBACK when the handler returns. If the handler throws, no PUBACK goes out.

> **Common mistake:** Sending the PUBACK as soon as the packet has been decoded, because it feels tidy. Every test on your desk will pass. You lose messages only when something goes wrong, and that is what QoS 1 was for.

## Living with doubles

At least once means sometimes twice. The receiver has to cope. In module 10 you met requests that can safely be repeated, and called them idempotent. The same thought decides how a command should be worded. Let us play it through.

## See it in C++

In `demos/lost_ack.cpp` a loop plays the network. The second confirmation gets lost, so the sender sends the second command again.

```cpp
// What "at least once" means for an LED. The network is played by a loop: the second
// confirmation gets lost, so the sender has to send the second message again.
#include <iostream>
#include <string>
#include <vector>

struct Led {
  bool on = false;
  void obey(const std::string& command) {
    if (command == "toggle") on = !on;
    if (command == "on") on = true;
    if (command == "off") on = false;
  }
};

void play(const std::vector<std::string>& commands) {
  Led led;
  int confirmations = 0;
  for (const std::string& command : commands) {
    bool confirmed = false;
    while (!confirmed) {                  // QoS 1: keep the message until it is confirmed
      led.obey(command);                  // it arrived ...
      confirmed = ++confirmations != 2;   // ... but the 2nd confirmation never comes back
      std::cout << "  " << command << " -> LED " << (led.on ? "on" : "off")
                << (confirmed ? "" : "   (confirmation lost)") << "\n";
    }
  }
  std::cout << "  the end: LED " << (led.on ? "on" : "off") << "\n";
}

int main() {
  std::cout << "commands that change something:\n";
  play({"toggle", "toggle"});    // on, then off again
  std::cout << "commands that name the result:\n";
  play({"on", "off"});
}
```

- The `while` loop is QoS 1 seen from the sender: keep the message until there is a receipt.
- The command arrives and is obeyed in every round. Only the receipt is lost. The sender cannot tell this apart from a lost command.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m17/lost_ack
commands that change something:
  toggle -> LED on
  toggle -> LED off   (confirmation lost)
  toggle -> LED on
  the end: LED on
commands that name the result:
  on -> LED on
  off -> LED off   (confirmation lost)
  off -> LED off
  the end: LED off
```

Both senders wanted the LED off at the end. The first one failed, and every single part of the system did its job. So a command names the result it wants, `on` or `off`. It never says `toggle`. For telemetry, each reading carries the time it was taken. A logbook that sees the same device, metric and time twice can drop one of them.

## Who sends it again?

This is easy to get wrong. TCP already repeats lost packets while the connection lives. So inside one connection, MQTT 3.1.1 has no need to send a message twice. The gap opens when the **connection** breaks between PUBLISH and PUBACK. Then somebody has to remember the message and send it on the next connection.

The format has a mark for such a repetition: bit 3 of a PUBLISH's first byte, the value `08`. It is called **DUP**, for duplicate. A first attempt with QoS 1 and no retain flag starts with `32`, a repeated one with `3a`.

- **When is it sent?** The standard demands a repetition in one case only: the client resumes its old session on a new connection, and a QoS 1 message from before has no PUBACK. There is no rule such as "no receipt after five seconds, so send it again".
- **What does it tell the receiver?** Only that this may not be the first attempt. The first one may have been lost on the way. So never throw a message away because of DUP.

`MqttClient` never sets DUP, and it does not look at it when a message comes in. Commands that survive a repetition need no such mark.

Our `MqttClient` does not do that, on purpose. It lives for one connection, and a Pi can lose its power as easily as its Wi-Fi. A list in memory would be gone. What the client does is keep honest books:

| Member | Tells you |
|---|---|
| `publish(message)` | the packet id, or 0 for QoS 0 |
| `on_ack(handler)` | calls the handler with the id when its PUBACK arrives |
| `unacked()` | how many messages have no receipt yet |

In module 20 a file on the SD card remembers readings until `on_ack` reports them safe.

> **Pi 4B limit:** Why not write every reading to the card right away? Because a microSD card wears out with every write. That is why the bookkeeping is separate from the storage. Module 20 decides what is worth a write.

What about the broker's leg? A client that connects without the "clean session" flag leaves its subscriptions behind, and the broker collects QoS 1 messages for it while it is away. We choose a clean session. Imagine a "red on" from three hours ago, delivered the moment the Pi is back. With a clean session the broker forgets an unconfirmed command when the connection ends. It does not repeat it, not even if the Pi crashed before it could confirm. The person who sent it can see that the device is offline, and can decide to send it again. The next lesson shows how.

> **On the bench:** Watch real receipts. The option `-d` makes the client talk about its packets: `mosquitto_pub -t demo/a -m hello -q 1 -d`. You see `sending PUBLISH (d0, q1, r0, m1, …)`, then `received PUBACK (Mid: 1, …)`. Try it again with `-q 0`. Which line is missing?

## Check yourself

1. You publish with QoS 1 and get the PUBACK. Has the logbook stored your message?

<details><summary>Answer</summary>You cannot know. The PUBACK comes from the broker and covers only the first leg. The logbook may be switched off.</details>

2. A sensor publishes with QoS 1. A phone has subscribed with QoS 0. How does the message travel to the phone?

<details><summary>Answer</summary>With QoS 0. For the second leg, the broker uses the lower one of the two.</details>

3. Is `{"brightness":"+10"}` a good command for QoS 1?

<details><summary>Answer</summary>No. If it arrives twice, the lamp is 20 brighter. Send the brightness you want, for example <code>70</code>.</details>

## Recap

- QoS 0 can lose a message. QoS 1 can deliver it twice. The packet id connects a PUBACK with its message.
- Obey first, confirm afterwards. A confirmation covers one leg only.
- Word your commands so that a repetition does no harm.

A receipt tells you that a message arrived. It cannot tell you that a device has stopped sending. For that, the broker has three tools, and they come next.
