# Sentinel's topics, and a broker with a lock

**Where we are.** You know the packets, the receipts and the presence tricks. MQTT leaves two big questions open. It does not say which topics exist, because that is your protocol, as SNP was in module 09. And your mosquitto lets every program on the Pi in, and nobody from outside. This lesson answers both. The table below is the contract for the rest of the course.

## The Sentinel topic table

The **device id** is a short name such as `sentinel-01`. One id does three jobs: it is a level in the topic, the MQTT client id and the user name.

| Topic | Direction | Payload | QoS | Retained |
|---|---|---|---|---|
| `sentinel/<device-id>/status` | device → broker | the text `online` or `offline` | 1 | **yes** |
| `sentinel/<device-id>/telemetry` | device → broker | one reading as flat JSON | 1 | no |
| `sentinel/<device-id>/command` | broker → device | one command as flat JSON | 1 | **no, never** |

```text
telemetry  {"metric":"temperature","value":21.5,
            "unit":"C","time_ms":1798117200282}

command    {"cmd":"led","led":"red","on":true}
```

The rules that belong to it:

1. The last will is `offline`, retained, QoS 1, on the status topic. After a planned stop the device publishes the same text itself.
2. After CONNACK the device first subscribes to its command topic, then publishes `online`. So "online" means "I am listening".
3. `time_ms` is the time of the measurement, in milliseconds since 1970, and not the time of sending.
4. Every command names itself in `cmd`. Later modules add commands, not topics.
5. A command names the wanted result, so that a repetition does no harm. There is no `toggle`.
6. The device ignores commands that are not valid or not known, and commands with the retain flag. A bad command never ends the connection.
7. A device id has 1 to 32 characters: `a` to `z`, `0` to `9` and `-`.

Why are telemetry and status separate? They answer different questions, and only one of them is worth retaining. Why is the id in the middle and not at the end? Because of the filters it makes possible:

| Filter | Gives you |
|---|---|
| `sentinel/+/status` | who is online, in the whole fleet |
| `sentinel/sentinel-01/#` | everything about one device |
| `sentinel/+/telemetry` | all readings, for a logbook |

> **Pi 4B limit:** The Pi has no battery-backed clock. As you saw in module 16, it wakes up with a time from before the power cut, until NTP corrects it. Two things follow. `time_ms` is too early. And the check of the broker's certificate is unreliable: one that was renewed while the Pi was off seems `not yet valid`, and one that has expired in the meantime is accepted. The device program in this module's lab does **not** wait for the clock. A refused connection is tried again until the clock is right, but the first readings after a power-on may carry a wrong time. Until module 20 closes this gap, run `clock_ready 60` from module 16 before you start the device.

## See it in C++

`demos/device_topics.cpp` turns the table into code: names, a payload, and decisions about commands. There is no network in it, so everything can be tested on its own.

```cpp
// The Sentinel topic table as code: which names a device uses, what it sends, what it obeys.
// No network. We play a few commands and look at the decisions.
#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

#include "nk/bytes.hpp"
#include "nk/json.hpp"
#include "nk/sensor.hpp"

// An id becomes one level of a topic. With "x/#" or "a/b" as an id, a device could end up in
// somebody else's topics. So we list what is allowed, and not what is forbidden.
bool valid_device_id(std::string_view id) {
  const auto allowed = [](char c) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
  };
  return !id.empty() && id.size() <= 32 && std::all_of(id.begin(), id.end(), allowed);
}

std::string topic(const std::string& device_id, const std::string& what) {
  if (!valid_device_id(device_id)) throw std::invalid_argument("bad device id " + device_id);
  return "sentinel/" + device_id + "/" + what;
}

// Decides what a command means, without doing it yet.
std::string understand(std::string_view json) {
  auto fields = nk::parse_flat_json(json);       // throws ParseError for anything but flat JSON
  if (fields["cmd"] != "led") throw nk::ParseError("unknown command");
  if (fields["on"] != "true" && fields["on"] != "false") throw nk::ParseError("on or off?");
  return "switch " + fields["led"] + (fields["on"] == "true" ? " on" : " off");
}

int main() {
  const std::string id = "sentinel-01";
  const nk::Reading reading = nk::SimulatedSensor().read();
  std::cout << topic(id, "telemetry") << "\n  "
            << nk::JsonObject()
                   .add("metric", reading.metric)
                   .add("value", reading.value)
                   .add("unit", reading.unit)
                   .add("time_ms", reading.unix_ms)
                   .str()
            << "\n";

  std::cout << topic(id, "command") << "\n";
  for (const char* json : {R"({"cmd":"led","led":"red","on":true})", R"({"cmd":"led","led":"red"})",
                           R"({"cmd":"reboot"})", "red on"}) {
    std::cout << "  " << json << "\n    ";
    try {
      std::cout << understand(json) << "\n";
    } catch (const nk::ParseError& problem) {
      std::cout << "ignored: " << problem.what() << "\n";
    }
  }
  try {
    topic("bench/#", "status");
  } catch (const std::invalid_argument& problem) {
    std::cout << problem.what() << "\n";
  }
}
```

- `R"(…)"` is a raw string, as in module 15: quotes inside it need no backslash.
- `fields["cmd"]` gives an empty text if the key is missing. That is not `led`, so a missing field and a wrong one end in the same place.
- `valid_device_id` lists what is allowed. A list of forbidden characters would be forgotten the day somebody finds a new one.

```text
pi@sentinel:~/course/code $ ./build/m17/device_topics
sentinel/sentinel-01/telemetry
  {"metric":"temperature","value":21,"unit":"C","time_ms":1798117082771}
sentinel/sentinel-01/command
  {"cmd":"led","led":"red","on":true}
    switch red on
  {"cmd":"led","led":"red"}
    ignored: on or off?
  {"cmd":"reboot"}
    ignored: unknown command
  red on
    ignored: JSON: expected '{' at position 0
bad device id bench/#
```

## Run it: the broker gets a lock

Whoever may publish to the command topic controls your hardware. So before the broker listens to the network, it gets three things: encryption, passwords, and rules about who may use which topic.

**The certificate.** You already have an authority: `~/home-ca` from module 16, lesson 2. The broker is a new server, so it gets a key and a certificate of its own, in the same three steps: key, application form, signature. The names are those under which clients will call it.

```text
pi@sentinel:~ $ cd ~/home-ca
$ openssl genpkey -algorithm EC \
    -pkeyopt ec_paramgen_curve:P-256 -out broker.key
$ openssl req -new -key broker.key \
    -subj "/CN=sentinel.local" \
    -addext "subjectAltName=DNS:sentinel.local,DNS:localhost" \
    -addext "extendedKeyUsage=serverAuth" \
    -out broker.csr
$ openssl x509 -req -in broker.csr -days 365 \
    -CA ca.pem -CAkey ca.key \
    -copy_extensions copy -out broker.pem
```

If you have moved `ca.key` to a safer computer, sign there: copy `broker.csr` over and bring `broker.pem` back. `broker.key` stays on the Pi.

A client needs only one file out of this folder, `ca.pem`. Give your MQTT clients a folder that holds nothing else, so that no program is ever pointed at the place where the keys are:

```text
$ mkdir -p ~/mqtt-certs && cp ca.pem ~/mqtt-certs/
```

Mosquitto runs as the user `mosquitto`, so that user must be able to read the key, and nobody else:

```text
$ sudo install -o mosquitto -g mosquitto -m 600 broker.key /etc/mosquitto/certs/
$ sudo install -o mosquitto -g mosquitto -m 644 broker.pem /etc/mosquitto/certs/
```

**The passwords.** One user for you, one for the device. The command asks for each password twice. `-c` creates the file, so use it only the first time: it replaces a file that is already there.

```text
$ sudo mosquitto_passwd -c /etc/mosquitto/passwd hub
$ sudo mosquitto_passwd /etc/mosquitto/passwd sentinel-01
```

**The rules.** They stand in an access control list, **ACL** for short: a file that says which user may read or write which topics. Create `/etc/mosquitto/acl` with `sudo nano`. In a `pattern` line, `%u` stands for the user name:

```conf
user hub
topic readwrite sentinel/#

pattern write sentinel/%u/status
pattern write sentinel/%u/telemetry
pattern read sentinel/%u/command
```

This is the reason why the user name is the device id. One stolen device can only pretend to be itself. (Why passwords, when module 16 praised client certificates? Mosquitto can check those as well. But a user name and a password work with every MQTT tool. TLS hides the password on its way, and that was the weak spot.) Everything that is not listed is forbidden.

```text
$ sudo chown mosquitto: /etc/mosquitto/passwd /etc/mosquitto/acl
$ sudo chmod 600 /etc/mosquitto/passwd /etc/mosquitto/acl
```

**The configuration.** Raspberry Pi OS leaves `/etc/mosquitto/mosquitto.conf` alone and reads every `.conf` file in `conf.d`. Create `/etc/mosquitto/conf.d/sentinel.conf`:

```conf
# Everybody must log in, on every listener.
allow_anonymous false
password_file /etc/mosquitto/passwd
acl_file /etc/mosquitto/acl

# Without encryption: only for programs on this Pi.
listener 1883 localhost

# For the network: TLS.
listener 8883
certfile /etc/mosquitto/certs/broker.pem
keyfile /etc/mosquitto/certs/broker.key
```

The first `listener` line ends the "local only" mode, so we have to say `localhost` ourselves. 8883 is the usual port for MQTT over TLS.

```text
$ sudo systemctl restart mosquitto
$ sudo tail -4 /var/log/mosquitto/mosquitto.log
1798117189: Opening ipv4 listen socket on port 1883.
1798117189: Opening ipv4 listen socket on port 8883.
1798117189: Opening ipv6 listen socket on port 8883.
1798117189: mosquitto version 2.0.18 running
```

This log comes from a machine without IPv6 on loopback. On your Pi, port 1883 has an IPv6 line too, and the version may be another one. What counts is that both ports appear, and `running` at the end.

> **Common mistake:** Forgetting the `chown`. The broker then refuses to start, with `Unable to open pwfile` or `Unable to load server key file … Permission denied` in the log. `sudo` created the files, so they belong to root.

**Try the lock.** To keep your password out of the command history, put the login into two files, one option per line:

```text
$ mkdir -p ~/.config
$ nano ~/.config/mosquitto_sub
$ cp ~/.config/mosquitto_sub ~/.config/mosquitto_pub
$ chmod 600 ~/.config/mosquitto_*
```

```text
-u hub
-P your-hub-password
```

On the Pi itself, `mosquitto_sub -t 'sentinel/#' -v` now logs in and works as before, through port 1883. The other door needs the CA file as well. This works from any computer in your network that has a copy of `ca.pem`:

```text
$ mosquitto_pub -h sentinel.local -p 8883 --cafile ~/mqtt-certs/ca.pem \
    -t sentinel/test/status -m hello
```

(On a laptop, add `-u hub -P …`.) A wrong password gives `Connection Refused: not authorised`. An address that is not in the certificate, such as `-h 127.0.0.1`, fails as well, and you know why from module 16.

One surprise: the rules work **silently**. Publish to `demo/a`, which `hub` may not use, and the broker even sends a PUBACK. The message is thrown away. MQTT 3.1.1 has no way to say "not allowed" to a publisher. If a message disappears, read the ACL file first.

> **On the bench:** The demos of lessons 2 and 4 have no password, so the locked broker turns them away: `raw_publish` now gets `20 02 00 05`. Which code is that? For experiments, start a second, open broker in a spare window with `/usr/sbin/mosquitto -p 1885`. Without a configuration file it lets everybody on this Pi in, as in lesson 1. Pass 1885 to the demo, and `-p 1885` to the tools.

> **Safety:** Keep port 8883 inside your home network. Do not forward it on your router. Module 23 puts a broker on the internet, after a security review.

## Check yourself

1. A device publishes `online` before it subscribes to its commands. What can go wrong?

<details><summary>Answer</summary>Somebody sees <code>online</code> and sends a command at once. The broker has no subscriber yet and drops it. That is why rule 2 fixes the order.</details>

2. `sentinel-02` was stolen, and the thief reads its password from the SD card. Can the thief switch the LEDs of `sentinel-01`?

<details><summary>Answer</summary>No. The pattern lines give the user <code>sentinel-02</code> only its own topics, and it may only read commands, not write them. Remove the user from the password file and restart the broker.</details>

## Recap

- Three topics per device: `status` is retained and has a will, `telemetry` and `command` are not retained.
- One id serves as topic level, client id and user name, and lets the broker keep devices apart.
- Outside this Pi, only TLS with a password. Files that mosquitto reads must belong to `mosquitto`.

Next, in the tutorial, you build a tool that sits on the wire and shows you every packet. You will want it in the lab.
