# Is it still there? Retained messages, last will, keep-alive

**Where we are.** After lesson 3, messages arrive and get receipts. But look at it from the reader's side. You open an app and want to know: is the Pi in the shed online? If the broker keeps nothing, you have to wait for the next message. And if none comes, is the Pi dead, or does it have nothing to say? In module 14 you answered that question for one connection, with heartbeats. MQTT has the parts built in.

## The note that stays on the board

I said that the broker does not keep messages. There is one exception. If a PUBLISH has the **retain** flag, the broker passes it on as usual **and** keeps it as the last known value of this topic. Whoever subscribes later gets it at once.

```text
pi@sentinel:~ $ mosquitto_pub -t garden/north/pump -m on -r
pi@sentinel:~ $ mosquitto_pub -t garden/north/temperature -m 19
pi@sentinel:~ $ mosquitto_sub -t 'garden/#' -v
garden/north/pump on
```

Both messages were sent before the subscription. The one with `-r` is there, the other is gone. Three details matter:

- One message per topic. A new retained message replaces the old one.
- An empty retained message deletes the note: `mosquitto_pub -t garden/north/pump -r -n`.
- On delivery, the retain flag tells the reader "this is old news". It is set only if the message comes from the board. Subscribers who were there at the time get their copy without the flag.

> **Common mistake:** Retaining a command. Someone sends `{"on":true}` with `-r`. From then on, the device gets that command after every reconnect, for weeks, and the LED seems to have a will of its own. Retain **states**, never commands. Our device ignores a command that arrives with the flag.

> **Pi 4B limit:** Mosquitto keeps its notes in memory and saves them to the SD card, every 30 minutes by default and when it stops. Retain what changes rarely, such as "online". A stream of readings has no place there.

## The letter to be opened in case of death

A device can say "offline" when it stops in an orderly way. It cannot do so when someone pulls the plug. So it leaves a letter with the broker when it connects, its **last will**: a topic, a payload, a QoS and a retain flag. The broker opens the letter if the connection ends without a DISCONNECT.

| What happens | Will published? |
|---|---|
| the client sends DISCONNECT, then closes | no |
| the program crashes, the kernel closes the socket | yes |
| the plug is pulled, silence | yes, but only once the broker notices |
| the client breaks the rules, the broker hangs up | yes |

Put both together and you have a presence display that needs no extra program:

1. CONNECT with the will `offline`, retained, on the device's status topic.
2. After CONNACK, publish `online`, retained, on the same topic.
3. For a planned stop, publish `offline` yourself, then send DISCONNECT.

At any moment the status topic holds the truth, or will hold it soon. "Soon" is the third row of the table. How does the broker notice silence?

## Keep-alive

From module 14 you know the problem. When the plug is pulled, nothing arrives, not even an end of stream. The connection is half open, and TCP can take many minutes to complain.

In CONNECT the client makes a promise: "you will hear from me at least every N seconds". Any packet counts. If there is nothing to say, the client sends a PINGREQ of two bytes, and the broker answers with PINGRESP. The broker's side of the rule: after one and a half times N without a packet, the client is considered dead. The broker closes the connection and publishes the will.

The client uses the same exchange to watch the broker. It sends a ping, and if no answer comes, the broker is gone. The standard leaves the exact timing to us. Our `MqttClient` splits the keep-alive time in two halves:

```text
 one direction
 falls silent    ping             give up
     |            |                  |
     |<-- N/2 --->|<------ N/2 ----->|
     0           15 s               30 s      (N = 30)
```

- The client notes two times: when it last **sent** a packet, and when it last **received** one. The older of the two counts.
- `tick()` does nothing until that older time is half a keep-alive time ago. Then it sends the ping.
- If the answer is not there after the other half, `tick()` throws. A dead broker is noticed within one keep-alive time.

So traffic in one direction is not enough to put off the ping:

| Sends | Receives | Ping? | Why |
|---|---|---|---|
| often | often | no | both sides are clearly alive |
| often | nothing | **yes** | is the broker still there? |
| nothing | often | **yes** | we promised the broker a sign of life |
| nothing | nothing | yes | both reasons |

The second row is easy to forget. A device that publishes with QoS 0 all day keeps sending and never hears anything. Without pings it would talk to a dead broker for hours. (With QoS 1 it is in the first row, because every PUBACK is something received.)

One trap remains. Suppose your program was busy for 20 seconds, with a slow sensor for example. The PINGRESP arrived long ago and waits in the socket. But your clock says "too late". If you give up now, you blame the broker for your own delay. So before `tick()` gives up, it reads everything that is already there, and only then decides.

## See it in C++

`demos/silent_client.cpp` promises a sign of life every 2 seconds. It keeps the promise for a while and then stops. The TCP connection stays in perfect health all the time.

```cpp
// A client that promises a sign of life every 2 seconds, keeps the promise for a while, and then
// falls silent. The TCP connection stays perfectly healthy. What does the broker do?
//   silent_client [PORT]        default: 1883
#include <array>
#include <chrono>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <string>
#include <system_error>
#include <thread>

#include "nk/bytes.hpp"
#include "nk/tcp.hpp"

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

int main(int argc, char** argv) {
  const nk::Bytes connect{
      0x10, 32,                                       // CONNECT, 32 more bytes
      0, 4, 'M', 'Q', 'T', 'T', 4,
      0x06,                                           // clean session (0x02) + there is a will (0x04)
      0, 2,                                           // keep-alive: 2 seconds
      0, 4, 'd', 'e', 'm', 'o',                       // client id
      0, 6, 'd', 'e', 'm', 'o', '/', 'w',             // will topic
      0, 6, 'I', ' ', 'd', 'i', 'e', 'd'};            // will payload
  const nk::Bytes pingreq{0xC0, 0};

  try {
    const auto port = static_cast<std::uint16_t>(argc > 1 ? std::stoi(argv[1]) : 1883);
    const nk::UniqueFd fd = nk::tcp_connect("localhost", port);
    nk::set_io_timeout(fd.get(), 10s);
    const auto start = Clock::now();
    const auto say = [&](const std::string& what) {
      std::cout << std::fixed << std::setprecision(1) << std::setw(4)
                << std::chrono::duration<double>(Clock::now() - start).count() << " s  " << what
                << std::endl;
    };

    std::array<std::uint8_t, 64> buffer;
    nk::send_all(fd.get(), connect);
    say("CONNECT sent, " + std::to_string(nk::recv_some(fd.get(), buffer)) + " bytes came back");
    for (int i = 0; i < 3; ++i) {
      std::this_thread::sleep_for(1500ms);
      nk::send_all(fd.get(), pingreq);
      say("PINGREQ sent, " + std::to_string(nk::recv_some(fd.get(), buffer)) + " bytes came back");
    }
    say("now we fall silent, and wait");
    if (nk::recv_some(fd.get(), buffer) == 0) say("the broker closed the connection");
  } catch (const std::exception& problem) {
    std::cerr << "silent_client: " << problem.what() << "\n";
    return 1;
  }
}
```

- The flags are `06`: clean session, and there is a will. So the will's topic and payload follow the client id.
- Each ping brings back two bytes, `d0 00`.
- The last `recv_some` waits. It returns 0 when the broker hangs up.

## Run it

Keep `mosquitto_sub -t 'demo/#' -v` running in the other window.

```text
pi@sentinel:~/course/code $ ./build/m17/silent_client
 0.0 s  CONNECT sent, 4 bytes came back
 1.5 s  PINGREQ sent, 2 bytes came back
 3.0 s  PINGREQ sent, 2 bytes came back
 4.5 s  PINGREQ sent, 2 bytes came back
 4.5 s  now we fall silent, and wait
10.2 s  the broker closed the connection
```

At that moment, `demo/w I died` appears in the other window. By the rule, the broker could have hung up after 3 seconds of silence. Mosquitto took almost 6, because it checks for silent clients only now and then. Your number will differ. Do not build anything that needs the exact second.

What is a good keep-alive time? A short one finds failures sooner and costs more traffic. Our default is 30 seconds. At rest, that is a ping of two bytes every 15 seconds, and a vanished device is reported in less than a minute. Longer times also risk that your router forgets the connection in its NAT table.

> **On the bench:** Start `silent_client` again and stop it with Ctrl-C while it is still pinging. When does the will appear now? The kernel closes the socket at once, the broker sees the end of the stream without a DISCONNECT, and nobody has to wait for a timeout.

## Check yourself

1. A new subscriber gets `online` with the retain flag set. Is the device online?

<details><summary>Answer</summary>As far as the broker knows. If the plug was pulled seconds ago, the broker may not have noticed yet. After at most one and a half keep-alive times plus a little, the topic says <code>offline</code>.</details>

2. A device crashes and its will is published without the retain flag. You open the app a minute later. What do you see?

<details><summary>Answer</summary>The old retained <code>online</code>. The will went to those who were subscribed at the time, and did not replace the note. A will for a status topic must be retained.</details>

3. A client publishes with QoS 0 every second. Does it still need pings?

<details><summary>Answer</summary>Not for the broker, which hears from it all the time. But the client itself receives nothing. So our client pings when half the keep-alive time has passed since the last packet <em>from</em> the broker, however much it sends. Otherwise it would not notice that the broker is dead.</details>

## Recap

- A retained message is the last known value of a topic. Retain states, never commands.
- The last will is published when a client vanishes without DISCONNECT.
- Pings keep the promise of the keep-alive time and show both sides that the other one is alive.

You now know every part. In the last lesson we decide how Sentinel uses them, and put a lock on the broker.
