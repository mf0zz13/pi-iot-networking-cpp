# The last look, and the road ahead

**Where we are.** The device survives a bad network (lessons 1 and 2), you know how to watch it for a day (lesson 3), and it reports to a broker on the internet (lesson 4). Along the way, from module 09 on, we made many decisions for security, one here and one there. Nobody has ever looked at all of them together. This lesson does. After that, we look at where you can go from here.

## The walk around the house

Before a long journey you walk around the house once more. You don't think about burglary in general. You go from window to window: is this one shut? The walk is boring, and it works, because it does not depend on your having a good idea at the right moment.

> **Key term — security review:** going through a system with a fixed list of questions, writing down for each one what is true, how you checked it, and what remains open.

The third part makes it honest. "Secure" is not a state that you reach. Some windows stay open because closing them costs too much. Then you want to know which ones.

## The list for Sentinel

| No. | Question | True for Sentinel | How to check |
|---|---|---|---|
| S1 | Which ports are open, and to whom? | page 8080 and discovery 7011, home network only | `open_doors`, below |
| S2 | Does anything travel unencrypted? | the page and the update files | `tcpdump` (module 06) |
| S3 | Does it check whom it talks to? | yes: chain and name, always | settings with a wrong `ca_file` |
| S4 | What happens with hostile input? | limits and `ParseError`, module 09 | send rubbish to every door |
| S5 | What may the program do on the Pi? | write one folder, open two devices | `systemd-analyze security sentinel` |
| S6 | Where are the secrets, and who can read them? | `sentinel.env`, root only | `ls -l /etc/sentinel` |
| S7 | What can a thief do with this one device? | lie about itself | `who_may` |
| S8 | Can I shut a device out? | one user less, one reload | try it with a spare user |
| S9 | Who can install software on it? | whoever has the update key | a manifest with a wrong signature |
| S10 | How do holes in *other* software get closed? | only if somebody updates the Pi | `apt list --upgradable` |
| S11 | Would I notice an attack? | failed logins are in the broker's log | read it once a week |

Lines S1 to S9 repeat what you have built. The last two are about something else: time. A device that is safe today and never changes is unsafe in three years. OpenSSL is on your Pi, holes will be found in it, and your updater doesn't touch it, because it only replaces `sentinel`. That is what the system's own updates are for. `unattended-upgrades` installs them on the Pi just as on the server.

### What stays open

- **The page has no lock.** Anybody in your home network can read the temperature. We accept that, and it is the reason why the page can't change anything (R7).
- **The card can be read.** Whoever holds it has the device's password. Our answer is S7 and S8: small rights and a quick way out.
- **There is one update key.** If it is lost, updates end. If it is stolen, everything ends. Larger companies keep it in a special box that signs but never hands out the key, and put a second public key on every device for the day of the change.

> **Common mistake:** Ticking a line because you remember having done it. In module 21 you gave the service few rights. Is that still true today? Perhaps you added a line on a hurried evening. Only the check counts, not the memory.

## See it in C++

S1 is the first question, and the kernel answers it. `demos/open_doors.cpp` reads four tables in `/proc/net` and sorts all waiting sockets into two groups: reachable from the network, or only from this machine.

```cpp
// Which ports of this machine wait for visitors, and who can reach them?
// The answer is in /proc/net: the same tables that ss reads.
#include <fstream>
#include <iomanip>
#include <iostream>
#include <set>
#include <sstream>
#include <string>
#include <utility>

struct Table {
  const char* file;
  const char* name;
  const char* waiting;    // state 0A = LISTEN; UDP has no states, unconnected sockets show 07
  std::size_t digits;     // of an address in hex
};

int main() {
  const Table tables[] = {{"/proc/net/tcp", "tcp", "0A", 8},
                          {"/proc/net/tcp6", "tcp", "0A", 32},
                          {"/proc/net/udp", "udp", "07", 8},
                          {"/proc/net/udp6", "udp", "07", 32}};
  int open = 0;
  std::set<std::pair<std::string, unsigned long>> inside;
  for (const Table& table : tables) {
    std::ifstream file(table.file);
    std::string line;
    std::getline(file, line);                       // the titles
    while (std::getline(file, line)) {
      std::istringstream columns(line);
      std::string slot, local, remote, state;
      columns >> slot >> local >> remote >> state;
      if (state != table.waiting) continue;
      const std::string address = local.substr(0, table.digits);
      const unsigned long port = std::stoul(local.substr(table.digits + 1), nullptr, 16);
      // 127.x.x.x is stored backwards (module 06), so the 7F stands at the end. ::1 likewise.
      const bool loopback = table.digits == 8 ? address.ends_with("7F")
                                              : address == "00000000000000000000000001000000" ||
                                                address.ends_with("FFFF00000100007F");
      if (loopback) {
        inside.insert({table.name, port});
        continue;
      }
      ++open;
      std::cout << table.name << std::setw(7) << port << "   open to the network"
                << (table.digits == 32 ? ", IPv6" : "") << "\n";
    }
  }
  for (const auto& [name, port] : inside) std::cout << name << std::setw(7) << port << "   only for this machine\n";
  std::cout << open << " open doors. For each of them: who opened it, and who needs it?\n";
}
```

- `0A` is the state "listening", and `7F` at the end is the 127 of the loopback addresses, stored backwards. Both are old friends from module 06.
- UDP has no state "listening". A UDP socket that is bound and not connected shows `07`.
- The last line of output is a question on purpose. The program can count doors. It can't know which ones you want.

## Run it

On our practice machine, with the device from module 22 and its broker running:

```text
$ ./build/m23/open_doors
@@DOORS@@
```

Here the page is only for this machine, because `http_address` was not set. The port with the high number belongs to nobody we know, and that is what the list is for. `sudo ss -tulpn` shows the program behind each port. On your Pi, expect 22 for SSH, 8080 and 7011 for Sentinel, 8883 for mosquitto if it still runs there, and 5353, the service that makes the name `sentinel.local` work.

> **Pi 4B limit:** A Raspberry Pi in a thousand identical boxes has a thousand identical weak spots. If you make more than one, give each its own passwords and its own SSH host keys. Copying a finished card copies all secrets with it.

> **On the bench:** Walk through S1 to S11 with your own device and write one sentence for each. Then ask the board itself: which *pin* is a door? The I²C bus and the button are wires that somebody can touch. If you put the device into a public corridor, they belong on the list as well.

## The road ahead

You have built every layer of a networked device by hand, once. That was a choice for learning. From now on you may use ready-made parts, and you will understand what they do. These are the roads that begin here:

| If you liked … | then look at … |
|---|---|
| the event loop (13, 14) | Boost.Asio and coroutines in C++20: the same loop, written as if it were blocking |
| the breadboard (03, 05) | microcontrollers such as the ESP32: MQTT and TLS with less than 1 MB of memory, and no Linux |
| protocols (09, 11, 17) | MQTT 5, CoAP, gRPC, and HTTP/2; read their specifications, you can do that now |
| packets and routing (18, 19) | eBPF and XDP: your own code inside the kernel's network path |
| shipping (20, 21) | Buildroot or Yocto: your own small Linux image, with A/B partitions for the whole system |
| security (16, 21) | hardware that keeps keys, fuzzing your parsers, threat models |
| numbers from many devices | a time-series database and a dashboard, fed by your logbook |

Two habits are worth more than any of these. Read the sources: RFC 9293 is TCP, RFC 8446 is TLS 1.3, and `man 7 tcp` tells you what Linux makes of it. And look at the wire. When something doesn't work and three people have three opinions, `tcpdump` has a recording.

## Check yourself

1. The review finds that the update files travel over plain HTTP. Must that be repaired?

<details><summary>Answer</summary>Not for authenticity: the signature protects the content (module 21). It does show others which version you run. Write it down as open and accepted, or serve the files over TLS. Both are answers. Leaving the line empty is not.</details>

2. <code>open_doors</code> shows port 1883 "open to the network". What has probably happened?

<details><summary>Answer</summary>Somebody wrote <code>listener 1883</code> without <code>localhost</code>. Now passwords cross the network unencrypted. Repair the line and restart mosquitto.</details>

3. Why is S10 on the list, although every line of Sentinel is correct?

<details><summary>Answer</summary>The program stands on OpenSSL, the C library and the kernel. A hole in one of them is a hole in the device, and only the system's updates close it.</details>

## Recap

- A review is a list, with a check for every line and a place for what stays open.
- Security has a date on it. Without updates of the system, a good device becomes a bad one.
- You know every layer now. Use ready-made parts from here on, and look underneath when they fail.

In the tutorial you build the recorder for the long soak. In the lab, the bad network.
