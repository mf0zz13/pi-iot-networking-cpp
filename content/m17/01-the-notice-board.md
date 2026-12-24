# The notice board: brokers, topics and wildcards

**Where we are.** Since module 09 your Pi can talk to one hub, and since module 16 it can do so through an encrypted `Stream`. But every program so far had to know its partner: an address, a port, and that the partner is running right now. That gets painful with a second device, a logbook and a phone that all want the same temperature. This module removes the partner.

## Pin it to the board

Think of a notice board in a hallway. You pin up a note under a heading. You do not know who will read it. Readers stop at the headings they care about, and they do not know who wrote the notes. Writer and reader never have to meet.

In MQTT, the hallway is a server called the **broker**. Everybody else is a client. A client can **publish** a message under a heading, the **topic**. It can also **subscribe** to topics, and then the broker sends it a copy of each new message.

```text
 Pi "bench-1"                          logbook
 +---------+   publish   +--------+  copy  +---------+
 | sensor  |-----------> |        |------> | reader  |
 +---------+             | broker |        +---------+
 Pi "bench-2"            |        |  copy  +---------+
 +---------+   publish   |        |------> | your    |
 | sensor  |-----------> |        | <------| laptop  |
 +---------+             +--------+ publish+---------+
```

> **Key term — publish/subscribe:** senders and receivers know only the broker and the names of topics. They do not know each other.

Here the picture of the notice board stops helping. The broker does not normally keep the note. It passes copies to whoever is subscribed at that moment, and forgets it. (Lesson 4 shows the exception.)

What does this buy you?

| Question | Direct connection (module 09) | With a broker |
|---|---|---|
| Who must be reachable from outside? | the Pi | only the broker |
| A second reader joins | the Pi needs a change | nobody notices |
| The reader is restarted | the Pi loses its connection | the Pi carries on |
| Works through your router's NAT? | only with port forwarding | yes: every client calls out |

The fourth row is why nearly every connected thermostat works this way. The price is that everything depends on one program, the broker.

## Install one

**Mosquitto** is a small, widely used broker. It is comfortable on a Pi. The second package contains two command-line clients:

```text
pi@sentinel:~ $ sudo apt install mosquitto mosquitto-clients
```

The broker starts at once, and again after every boot. `systemctl status mosquitto` shows whether it is running; `q` leaves the display. Now ask where it listens:

```text
pi@sentinel:~ $ ss -tln | grep 1883
LISTEN 0      100        127.0.0.1:1883       0.0.0.0:*
```

(On your Pi a second line with `[::1]:1883` appears, the same for IPv6.) Port 1883 is the usual one for MQTT without encryption. From module 08 you know what `127.0.0.1` means: only programs on this Pi can connect. Mosquitto does this on purpose as long as nobody has configured it. Its log says so:

```text
Starting in local only mode. Connections will only be
possible from clients running on this machine.
```

Leave it like this for now. In lesson 5 you open it to the network, with a lock on the door.

## Topics have levels

A topic is a text such as `garden/north/temperature`. The `/` splits it into **levels**. You do not create topics: publishing to one is enough. Upper and lower case count.

A subscription uses a **filter**. That is either an exact topic, or a pattern with one of two wildcards:

| Wildcard | Stands for | Where it may be |
|---|---|---|
| `+` | exactly one level, whatever its text | alone in any level |
| `#` | this level and everything below | alone, and only at the end |

Some decisions the broker takes:

| Filter | Topic | Match? | Why |
|---|---|---|---|
| `garden/+/pump` | `garden/north/pump` | yes | `+` is `north` |
| `garden/+` | `garden/north/pump` | no | one level too many |
| `garden/#` | `garden/north/pump` | yes | everything below |
| `garden/#` | `garden` | yes | `#` includes the level above it |
| `garden/#` | `gardener` | no | `garden` is not the same level text |
| `+` | `/pump` | no | a leading `/` makes an empty first level, so there are two |
| `#` | `$SYS/broker/version` | no | see below |

Topics that begin with `$` belong to the broker, which reports about itself there. A filter that starts with a wildcard never matches them. You have to ask for them by name: `$SYS/#`.

Wildcards are for subscribers only. A message always has one exact topic.

## Try it

Open two SSH windows. The first one subscribes; `-t` is the filter and `-v` also prints the topic. The quotes matter, because the shell has its own ideas about `#` and `$`.

```text
pi@sentinel:~ $ mosquitto_sub -t 'garden/#' -v
```

In the second window, publish:

```text
pi@sentinel:~ $ mosquitto_pub -t garden/north/temperature -m 18.5
pi@sentinel:~ $ mosquitto_pub -t garden/north/pump -m on
pi@sentinel:~ $ mosquitto_pub -t garden -m hello
```

The first window shows:

```text
garden/north/temperature 18.5
garden/north/pump on
garden hello
```

Stop it with Ctrl-C, publish once more and subscribe again. The message you sent in between is gone.

## See it in C++

`demos/prefix_trap.cpp` is a broker without a network: a list of subscriptions and a loop. It also contains a mistake that looks like a clever shortcut.

```cpp
// A broker in 20 lines, inside one program: no network, only the idea. It also shows why a
// broker must not compare topics letter by letter.
#include <functional>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

class Board {
 public:
  using Handler = std::function<void(const std::string& topic, const std::string& text)>;

  void subscribe(std::string beginning, Handler handler) {
    readers_.emplace_back(std::move(beginning), std::move(handler));
  }

  // The writer does not know who reads, or whether anybody does. It gets the number back only so
  // that we can print it.
  int publish(const std::string& topic, const std::string& text) const {
    int copies = 0;
    for (const auto& [beginning, handler] : readers_) {
      if (!topic.starts_with(beginning)) continue;   // looks reasonable, and is wrong
      handler(topic, text);
      ++copies;
    }
    return copies;
  }

 private:
  std::vector<std::pair<std::string, Handler>> readers_;
};

int main() {
  Board board;
  const auto reader = [](const std::string& name) {
    return [name](const std::string& topic, const std::string& text) {
      std::cout << "  " << name << " reads " << topic << ": " << text << "\n";
    };
  };
  board.subscribe("sentinel", reader("logbook"));
  board.subscribe("sentinel/bench-1", reader("alarm for bench-1"));

  for (const auto& [topic, text] : std::vector<std::pair<std::string, std::string>>{
           {"sentinel/bench-1/status", "offline"},
           {"sentinel/bench-10/status", "offline"},
           {"garden/pump", "off"}}) {
    std::cout << "publish " << topic << "\n";
    const int copies = board.publish(topic, text);
    std::cout << "  copies: " << copies << "\n";
  }
}
```

- `subscribe` stores a text and a function. That pair is all a broker knows about a reader.
- `publish` walks through the readers. The writer never sees them. Zero copies is a perfectly good result, not an error.
- `starts_with` stands in for the wildcard `#`: "everything that begins like this".

## Run it

```text
pi@sentinel:~/course/code $ cmake -S m17-mqtt -B build/m17
pi@sentinel:~/course/code $ cmake --build build/m17 -j2
pi@sentinel:~/course/code $ ./build/m17/prefix_trap
publish sentinel/bench-1/status
  logbook reads sentinel/bench-1/status: offline
  alarm for bench-1 reads sentinel/bench-1/status: offline
  copies: 2
publish sentinel/bench-10/status
  logbook reads sentinel/bench-10/status: offline
  alarm for bench-1 reads sentinel/bench-10/status: offline
  copies: 2
publish garden/pump
  copies: 0
```

The sixth line is the bug. The alarm for `bench-1` rings because `bench-10` went offline. As letters, `sentinel/bench-10` does begin with `sentinel/bench-1`. As levels, they have nothing to do with each other.

> **Common mistake:** Treating a topic as a text with some slashes in it. Compare level by level, always. In a workshop with nine devices the shortcut passes every test. The tenth device breaks it.

> **On the bench:** Subscribe with `mosquitto_sub -t sensor/cpu -v` in one window. In the other, publish a real value: `mosquitto_pub -t sensor/cpu -m "$(cat /sys/class/thermal/thermal_zone0/temp)"`. The shell runs the command inside `$(…)` and puts its output in its place. Expected on the Pi: `sensor/cpu 48212`, with your own number.

## Check yourself

1. Which filter gives you the temperature of every bed in the garden, and nothing else?

<details><summary>Answer</summary><code>garden/+/temperature</code>. With <code>garden/#</code> you would get the pumps, too.</details>

2. Nobody is subscribed to `garden/north/pump`. You publish `on`. Do you get an error?

<details><summary>Answer</summary>No. The broker accepts the message, finds no reader and drops it. A publisher never learns how many readers there were.</details>

3. Is `garden/#/pump` a valid filter?

<details><summary>Answer</summary>No. <code>#</code> is only allowed at the end. For one unknown level in the middle, use <code>+</code>.</details>

## Recap

- Clients talk to the broker only. Publishers and subscribers do not know each other.
- Topics are made of levels. `+` stands for one level, `#` for this level and everything below it.
- An unconfigured mosquitto listens on port 1883 for programs on the same Pi only.

`mosquitto_pub` did all the talking so far. In the next lesson you do its job yourself, one byte at a time.
