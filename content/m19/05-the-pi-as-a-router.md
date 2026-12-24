# The Pi between cable and Wi-Fi

**Where we are.** You know what a router decides (lesson 2) and how NAT keeps its table (lesson 4). Now the Pi 4B does it for real: a laptop on its Ethernet connector reaches the internet through the Pi's Wi-Fi. The kernel does the work, because it is fast and tested. Your part is to give it the right orders, in an order that does not lock you out.

## Why a router and not a switch?

It would be nice to let the Pi act as a plain switch, so that the laptop becomes part of your home network. With two cables that works. Between a cable and Wi-Fi it does not: your Wi-Fi access point accepts only frames that come from the MAC address which logged in, and that is the Pi's. A frame with the laptop's address as its sender is refused.

> **Pi 4B limit:** The board has one Ethernet connector, and its other interface is a Wi-Fi client. That decides the design. The Pi must **route**, so that every frame on the air carries its own MAC address. And it must use **NAT**, because your home router knows nothing about a new network behind the Pi and would send the answers in the wrong direction.

```text
 laptop             Pi 4B                 home router
 192.168.50.x --- eth0        wlan0 ~~~~~ 192.168.1.1 --- internet
             192.168.50.1  192.168.1.50
        inside                      outside
```

## Rehearse it in rooms

The script builds this house, with the same names for the interfaces: `sudo bash demos/rooms.sh house`. The rooms are `laptop`, `pi` and `house`. Put `sudo` in front of the commands below. First, only the switch from lesson 1:

```text
$ ip netns exec pi sysctl -w net.ipv4.ip_forward=1
$ ip netns exec laptop ping -c 1 -W 1 192.168.1.1
1 packets transmitted, 0 received, 100% packet loss, time 0ms
```

A recorder in the room `house` shows that the ping arrived there:

```text
IP 192.168.50.10 > 192.168.1.1: ICMP echo request, id 18422, seq 1
```

There is a question and no answer. `house` has no route to 192.168.50.0/24. So we need NAT. In Linux that is the job of **nftables**, the packet filter of the kernel. Its command is `nft`. These are the rules, in `demos/router.nft`:

```text
table ip pi_router {
  chain forward {
    type filter hook forward priority filter; policy drop;
    iifname "eth0" oifname "wlan0" accept
    iifname "wlan0" oifname "eth0" ct state established,related accept
  }
  chain postrouting {
    type nat hook postrouting priority srcnat;
    oifname "wlan0" masquerade
  }
}
```

> **Key term — Chain and hook:** a chain is a list of rules, and the hook says at which point of a packet's way it is asked. `forward` sees packets that pass through. `postrouting` sees them last, after the route is chosen.

- `iifname` is the interface where the packet came in, `oifname` the one where it goes out.
- **Policy drop:** whatever no rule accepts is thrown away. From the inside, everything may go out.
- From the outside, only what belongs to a known conversation may come in. `ct` stands for *connection tracking*. That is the kernel's own, stricter version of your NAT table.
- `masquerade` replaces the sender with the address that `wlan0` has at that moment. It fits, because on Wi-Fi the address comes from DHCP and can change.

```text
$ ip netns exec pi nft -f demos/router.nft
$ ip netns exec laptop ping -c 2 192.168.1.1
64 bytes from 192.168.1.1: icmp_seq=1 ttl=63 time=0.097 ms
64 bytes from 192.168.1.1: icmp_seq=2 ttl=63 time=0.071 ms
```

And the recorder in `house` sees a different sender:

```text
IP 192.168.1.50 > 192.168.1.1: ICMP echo request, id 18473, seq 1
IP 192.168.1.1 > 192.168.1.50: ICMP echo reply, id 18473, seq 1
```

## See it in C++: which way does your SSH come in?

Before you touch the real Pi, you must know one thing: which interface carries your SSH session? If you change that one, your window freezes and you cannot undo the change. SSH leaves the answer in an environment variable, `SSH_CONNECTION`. `demos/ssh_path.cpp` finds the interface that belongs to it:

```cpp
// Which interface carries your SSH session? Find out BEFORE you change a network setting.
// No sudo: SSH leaves its addresses in the environment of your shell, and sudo removes them.
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <netinet/in.h>

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>

#include "nk/error.hpp"

// The name of the interface that has this IPv4 address, or "" if none has it.
std::string interface_with(const std::string& address) {
  ifaddrs* raw = nullptr;
  if (::getifaddrs(&raw) < 0) nk::throw_errno("getifaddrs");
  const std::unique_ptr<ifaddrs, void (*)(ifaddrs*)> list(raw, ::freeifaddrs);
  for (const ifaddrs* entry = list.get(); entry != nullptr; entry = entry->ifa_next) {
    if (entry->ifa_addr == nullptr || entry->ifa_addr->sa_family != AF_INET) continue;
    char text[INET_ADDRSTRLEN];
    const auto* v4 = reinterpret_cast<const sockaddr_in*>(entry->ifa_addr);
    ::inet_ntop(AF_INET, &v4->sin_addr, text, sizeof text);
    if (address == text) return entry->ifa_name;
  }
  return "";
}

int main() {
  try {
    int forwarding = 0;
    std::ifstream("/proc/sys/net/ipv4/ip_forward") >> forwarding;
    std::cout << "forwarding: " << (forwarding ? "on" : "off") << "\n";

    // "client-address client-port our-address our-port"
    const char* connection = std::getenv("SSH_CONNECTION");
    if (connection == nullptr) {
      std::cout << "ssh: no session (or started with sudo)\n";
      return 1;
    }
    std::istringstream fields(connection);
    std::string client, client_port, ours;
    fields >> client >> client_port >> ours;

    const std::string name = interface_with(ours);
    if (name.empty()) {
      std::cout << "ssh: from " << client << " to " << ours << ", not an IPv4 address of an interface here\n";
      return 1;
    }
    std::cout << "ssh: from " << client << " through " << name << "\n"
              << "do not touch " << name << " in this session\n";
  } catch (const std::system_error& problem) {
    std::cerr << "ssh_path: " << problem.what() << "\n";
    return 1;
  }
}
```

`getifaddrs` returns a C list of all addresses, and the `unique_ptr` with `freeifaddrs` as its deleter gives it back, as you did with the OpenSSL objects in module 16. Run it **without** `sudo`, since `sudo` removes the variable. Expected on the Pi:

```text
$ g++ -std=c++20 -Wall -Wextra -Wpedantic -I netkit/include \
    m19-pi-router/demos/ssh_path.cpp -o /tmp/ssh_path
$ /tmp/ssh_path
forwarding: off
ssh: from 192.168.1.23 through wlan0
do not touch wlan0 in this session
```

## Run it on the Pi: the safe order

> **Safety:** Changing Wi-Fi or routing can cut your SSH session. Follow the order below. And **never** connect `eth0` to your home router while the Pi is sharing on it. The Pi would hand out addresses on your home network, next to the real DHCP server, and other devices in the house would lose their connection.

**1. SSH must run through `wlan0`.** If `ssh_path` says `eth0`, connect the Wi-Fi first with `sudo nmcli device wifi connect "NAME" --ask`. It asks for the password, so that it does not end up in the list of your commands. Find the new address with `ip -br addr show wlan0`, log in again with that address, and check with `ssh_path`.

**2. Take the cable to the home router out of the Pi.** Connect the laptop to the Pi's `eth0` instead.

**3. Prepare the way back before you go.** This command undoes the change in ten minutes, whether you can still log in or not:

```text
$ sudo systemd-run --on-active=10min --unit=way-back \
    nmcli connection down pi-router
```

**4. Describe the connection, then switch it on.**

```text
$ sudo nmcli connection add type ethernet ifname eth0 \
    con-name pi-router connection.autoconnect no \
    ipv4.method shared ipv4.addresses 192.168.50.1/24 \
    ipv6.method disabled
$ sudo nmcli connection up pi-router
```

`ipv4.method shared` is the whole router in one word. NetworkManager gives `eth0` the address, sets `ip_forward` to 1, loads nftables rules with a masquerade, and starts a small DHCP and DNS server for the laptop. `autoconnect no` is your second way back: after a restart the Pi is an ordinary computer again. If your home network itself is 192.168.50.x, take another number, such as 192.168.77.1/24. The same network on both sides would confuse the Pi's routing table.

**5. Check.** Expected on the Pi:

```text
$ cat /proc/sys/net/ipv4/ip_forward
1
$ ip -br addr show eth0
eth0             UP             192.168.50.1/24
$ sudo nft list ruleset
table ip nm-shared-eth0 {
  ...
```

Compare the rules with ours: you will find a `masquerade` and `ct state` again. The laptop gets an address that begins with 192.168.50. If you now switch off the laptop's Wi-Fi, your SSH window freezes, because it came in through the home network. Open a new one over the cable: `ssh pi@192.168.50.1`. If a web page opens too, the Pi is your router.

**6. Go back.** Do this from an SSH session through Wi-Fi, because it takes the address away from the cable:

```text
$ sudo nmcli connection down pi-router
$ sudo systemctl stop way-back.timer
```

`ip_forward` may stay at 1; a restart sets it to 0. The profile remains for next time. `sudo nmcli connection delete pi-router` removes it.

| If you are locked out | Do this |
|---|---|
| within ten minutes | wait; the timer switches the sharing off |
| still locked out | connect the laptop by cable and try `ssh pi@192.168.50.1` |
| nothing helps | take the power away and give it back; `autoconnect no` does the rest |

Pulling the plug is the last choice, since it can damage the files on the microSD card.

> **Common mistake:** Adding a chain with `hook input` and `policy drop` over SSH. `input` sees the packets for the Pi itself, and your own session is among them. Our rules use only `forward` and `postrouting`.

> **On the bench:** `demos/router_lights.cpp` shows the router on your LEDs: green for "ready to route", yellow for packets on the inside, red if something is missing. Compile it like the others and run `/tmp/router_lights`, without `sudo`. The button prints the totals. It counts only `eth0`, because your SSH session on `wlan0` would keep the yellow LED busy.

No laptop with an Ethernet connector? Then the rehearsal is your exercise. In the room `pi` you type the same commands as on a real router.

## Check yourself

1. With our rules, can a computer in your home network open a connection to the laptop behind the Pi?

<details><summary>Answer</summary>No. The packet comes in through <code>wlan0</code> and belongs to no known conversation, so the policy drops it. That is a rule, not a side effect of NAT.</details>

2. Why does the masquerade stand in `postrouting` and not in `forward`?

<details><summary>Answer</summary>The new sender is the address of the interface through which the packet leaves. That is known only after the route has been chosen.</details>

3. You start `pi-router` while the Pi's `eth0` is still connected to the home router. What goes wrong?

<details><summary>Answer</summary>The Pi offers addresses to all devices in the house. Some take one from 192.168.50.x and send their traffic to the Pi. Take the cable out first.</details>

## Recap

- Between a cable and a Wi-Fi client, the Pi must route and use NAT; a switch does not work there.
- `ip_forward` lets packets through, `masquerade` brings the answers back, and `policy drop` decides who may come in.
- Before you change a network over SSH: know your interface, prepare the way back, make a restart undo it.

Next you build something in between: a cable made of C++ that you can unplug with the button.
