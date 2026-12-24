# Out into the world

**Where we are.** Sentinel has always talked to a broker at home. Module 17 asked you to keep port 8883 inside your network, and promised a better way for later. It is later. After this lesson you can stand on a train and see the temperature of your desk. And no door of your home will be open for that.

## Who calls whom?

Imagine a company without a phone number. Nobody can call it. But every morning it calls its answering service, asks for messages and stays on the line. Whoever wants something calls the answering service.

That is how Sentinel works already. Remember NAT from modules 06 and 19: your router lets conversations out and writes them into a table. An answer finds its entry. A stranger from outside finds none, and the packet is dropped.

```text
   home                 |        internet
                        |
 +----------+  out +--------+  out   +------------+
 | sentinel |----->| router |------->| broker     |
 +----------+      +--------+        | :8883, TLS |
   no open port    no forwarding     +------------+
                        |                  ^
                        |                  | out
                        |             +---------+
                        |             | laptop, |
                        |             | phone   |
                        |             +---------+
```

Everybody calls the broker, and nobody calls the device. A command from the train travels *back* along the connection that the device has opened. So there is nothing to change in the router. If a guide tells you to forward a port to an IoT device, close the guide.

One detail: the router forgets entries that have been silent for some minutes. Our keep-alive of 30 seconds speaks up often enough. It was not made for this, but it helps.

> **Common mistake:** Counting on NAT as a wall. It isn't one (module 19), and with IPv6 there is usually no NAT at all: every device has its own public address. Then the router has a real firewall, and that one is normally closed towards the inside. Look at the setting once. And don't forget your neighbours *inside*: a cheap camera in the same Wi-Fi reaches your status page without passing any router.

## Two ways to a broker

| | A small rented server | A hosted broker |
|---|---|---|
| you get | a Linux machine with a public address | an address, a port and a page for settings |
| you look after | everything: updates, firewall, certificates, backups | users and rules |
| certificate | from your own CA, as in module 17 | from a public CA |
| `ca_file` in the settings | your `ca.pem` | leave it out: the system's CAs |
| topic names | yours | ask: some services dictate them |
| good for | learning, full control | a fleet, and nights without worry |

The smallest server on offer is enough. Mosquitto with a handful of devices needs some tens of megabytes of memory and hardly any processor time.

If you prefer a hosted broker, check these before you sign up: MQTT 3.1.1 with QoS 1, retained messages and last will, TLS on 8883, **one login per device**, rules per topic, and a limit on messages that is above yours. You know yours from module 22: 8640 a day.

## The server, step by step

The files are in `m23-capstone-prove/server/`. `203.0.113.7` stands for the address of your server. (This range is reserved for examples.)

**1. Lock the front door first.** Log in with an SSH key, switch off passwords for SSH (`PasswordAuthentication no` in a file under `/etc/ssh/sshd_config.d/`), and install updates. Keep the first session open until a second one works. Automatic security updates come with the package `unattended-upgrades`.

**2. A firewall with two doors.** `nftables.conf` uses only words from module 19:

```text
table inet filter {
  chain input {
    type filter hook input priority filter; policy drop;
    iif lo accept
    ct state established,related accept
    meta l4proto { icmp, ipv6-icmp } accept
    tcp dport { 22, 8883 } accept
  }
}
```

Everything that is not mentioned is dropped. Try it with the way back from module 19 in place, because a mistake in the SSH line locks you out.

**3. A certificate.** At home, in `~/mqtt-certs`, where your CA lives. A server without a name can have its address in the certificate:

```text
$ openssl req -x509 -nodes -days 825 \
    -newkey ec -pkeyopt ec_paramgen_curve:P-256 \
    -CA ca.pem -CAkey ca.key -subj /CN=sentinel-cloud \
    -addext "subjectAltName=IP:203.0.113.7" \
    -addext "basicConstraints=critical,CA:FALSE" \
    -keyout cloud.key -out cloud.pem
$ openssl verify -CAfile ca.pem -verify_ip 203.0.113.7 cloud.pem
cloud.pem: OK
```

Copy `cloud.key` and `cloud.pem` to the server and install them as `broker.key` and `broker.pem`, as in module 17. **`ca.key` stays at home.** Whoever has it can issue certificates that all your devices believe.

**4. The broker.** `cloud.conf` goes to `/etc/mosquitto/conf.d/`:

```conf
# mosquitto on a server with a public address. Install as /etc/mosquitto/conf.d/cloud.conf
allow_anonymous false
password_file /etc/mosquitto/passwd
acl_file /etc/mosquitto/acl

# One door, and it needs TLS. There is no listener on 1883 at all.
listener 8883
certfile /etc/mosquitto/certs/broker.pem
keyfile /etc/mosquitto/certs/broker.key
# The broker throws out the old client when a new one comes with the same id. So the id must be the
# name that the password belongs to, or any device could throw out any other.
use_username_as_clientid true

# Our packets are small. Whoever sends something big is wrong here.
max_packet_size 2048
max_connections 200
# The logbook may be away for a day: 8640 readings per device.
max_queued_messages 20000
```

Compare it with module 17. The listener for programs without encryption is gone. And there is one new line, `use_username_as_clientid`. Without it, we tried this: `sentinel-02`, with its own correct password, connects under the client id `sentinel-01`. The broker's log:

```text
Client sentinel-01 already connected, closing old connection.
New client connected … as sentinel-01 (…, u'sentinel-01').
Client sentinel-01 already connected, closing old connection.
New client connected … as sentinel-01 (…, u'sentinel-02').
```

The thief could not read or write anything of the other device. But it could throw it out, again and again. With the new line, the broker uses the user name as the id, and this door is shut.

**5. Who may do what.** The rules file, `server/acl`:

```conf
# Who may use which topic. Everything that is not listed is forbidden.

# For your eyes: sees everything, changes nothing.
user watch
topic read sentinel/#

# For your hand: gives commands, to any device.
user hub
topic write sentinel/+/command

# The program that writes down all readings.
user logbook
topic read sentinel/+/telemetry

# Every device: only under its own name.
pattern write sentinel/%u/status
pattern write sentinel/%u/telemetry
pattern read sentinel/%u/command
```

The last three lines are the same as in module 17, and they carry the whole fleet. A hundredth device needs a password and no new rule. New is that *you* are three users now. The program that writes down readings has no right to give commands, so nobody can steal that right from it. There is also a practical reason: with the user name as the id, one user can be connected only once.

## See it in C++

A rules file is a program without a compiler. Nobody complains about a mistake in it. `demos/who_may.cpp` reads the file and prints what it allows.

```cpp
// Asks an ACL file of mosquitto: which user may do what? No broker is involved.
//   who_may ACL_FILE USER...
// Understands the lines that this course uses: "user NAME", "topic ACCESS FILTER" and
// "pattern ACCESS FILTER" with %u for the user name. ACCESS is read, write or readwrite.
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "nk/mqtt.hpp"

struct Rule {
  std::string user;                // empty: for everybody
  std::string access, filter;
};

std::vector<Rule> load(const std::string& path) {
  std::ifstream file(path);
  if (!file) throw std::runtime_error("cannot read " + path);
  std::vector<Rule> rules;
  std::string user;
  for (std::string line; std::getline(file, line);) {
    std::istringstream words(line);
    std::string kind, access, filter;
    words >> kind;
    if (kind.empty() || kind[0] == '#') continue;
    if (kind == "user") {
      words >> user;
      continue;
    }
    words >> access >> filter;
    if ((kind != "topic" && kind != "pattern") || filter.empty() || (kind == "topic" && user.empty()) ||
        (access != "read" && access != "write" && access != "readwrite")) {
      throw std::runtime_error("this line is not understood: " + line);   // never guess about rights
    }
    rules.push_back({kind == "topic" ? user : "", access, filter});
  }
  return rules;
}

// No rule fits: no. That is the most important line of the program.
bool may(const std::vector<Rule>& rules, const std::string& user, const std::string& action, const std::string& topic) {
  for (const Rule& rule : rules) {
    if (!rule.user.empty() && rule.user != user) continue;
    if (rule.access != action && rule.access != "readwrite") continue;
    std::string filter = rule.filter;
    if (rule.user.empty()) {
      if (const auto at = filter.find("%u"); at != std::string::npos) filter.replace(at, 2, user);
    }
    if (nk::topic_matches(filter, topic)) return true;
  }
  return false;
}

int main(int argc, char** argv) {
  if (argc < 3) {
    std::cerr << "usage: who_may ACL_FILE USER...\n";
    return 2;
  }
  try {
    const std::vector<Rule> rules = load(argv[1]);
    std::cout << std::left << std::setw(32) << "topic";
    for (int i = 2; i < argc; ++i) std::cout << std::setw(13) << argv[i];
    std::cout << "\n";
    for (const char* device : {"sentinel-01", "sentinel-02"}) {
      for (const char* level : {"status", "telemetry", "command"}) {
        const std::string topic = std::string("sentinel/") + device + "/" + level;
        std::cout << std::setw(32) << topic;
        for (int i = 2; i < argc; ++i) {
          const std::string rights = std::string(may(rules, argv[i], "read", topic) ? "read " : "") +
                                     (may(rules, argv[i], "write", topic) ? "write" : "");
          std::cout << std::setw(13) << (rights.empty() ? "-" : rights);
        }
        std::cout << "\n";
      }
    }
  } catch (const std::exception& problem) {
    std::cerr << problem.what() << "\n";
    return 1;
  }
}
```

- `return false` at the end of `may` is the most important line: what is not allowed is forbidden.
- `nk::topic_matches` is your own function from module 17.
- An unknown line is an error. A checker that skips what it doesn't understand would call a broken file safe.

## Run it

```text
$ ./build/m23/who_may m23-capstone-prove/server/acl \
      watch hub logbook sentinel-02
topic                           watch        hub          logbook      sentinel-02
sentinel/sentinel-01/status     read         -            -            -
sentinel/sentinel-01/telemetry  read         -            read         -
sentinel/sentinel-01/command    read         write        -            -
sentinel/sentinel-02/status     read         -            -            write
sentinel/sentinel-02/telemetry  read         -            read         write
sentinel/sentinel-02/command    read         write        -            read
```

Read the last column. It is what a thief can do with the card of `sentinel-02`: lie about its own temperature. We tried the same rules with a real mosquitto. A forged reading for `sentinel-01` was confirmed with a PUBACK, and nobody ever received it.

**A device gets lost.** Delete its user and let the broker read its files again:

```text
$ sudo mosquitto_passwd -D /etc/mosquitto/passwd sentinel-02
$ sudo systemctl reload mosquitto
```

In our trial, the device was thrown out within a second of the reload, and its next attempt got "not authorised".

> **Pi 4B limit:** The Pi has no safe place for a secret. Whoever takes the card can read every file on it, whatever its permissions say. So plan for it: one login per device, small rights, and a way to withdraw them within a minute.

> **On the bench:** Move the device out. In `/etc/sentinel/sentinel.conf`, change only `broker`, restart the service, and watch for green. Then switch your phone to the mobile network and follow the device from there with any MQTT app and the user `watch`. The lamp on your desk is on the internet, and your router has not changed.

## Check yourself

1. Why does a command reach the device, although the router lets nobody in?

<details><summary>Answer</summary>It arrives on the connection that the device has opened itself. For the router it is an answer in a known conversation.</details>

2. You move to a hosted broker and leave <code>ca_file = /etc/sentinel/ca.pem</code> in the settings. What do you see?

<details><summary>Answer</summary>Red and yellow, and "certificate" in the journal. The broker's certificate comes from a public CA, and your device trusts only yours. Delete the line, and it uses the CAs of the system.</details>

3. Why does the user <code>logbook</code> not get <code>readwrite</code>, although it is your own program?

<details><summary>Answer</summary>It never writes. A right that it doesn't need is only useful for somebody who has stolen its password.</details>

## Recap

- Everybody calls the broker. The device opens no port, and the router needs no change.
- On your own server you need: SSH keys, a firewall, TLS only, one login per program and per device, small rights.
- The CA key stays at home, and one lost device costs one line in the password file.

Now the device is where strangers are. The last lesson asks what they could find.
