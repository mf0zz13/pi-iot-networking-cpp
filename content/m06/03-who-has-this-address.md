# Who has 192.168.1.23?

**Where we are.** The link is up (lesson 2). At home your Pi shares the network with a laptop, some phones and a router. A program knows the laptop only by its IP address. A frame needs another kind of address. This lesson shows how the Pi finds the one that belongs to the other, and you watch it do so.

## A room full of name tags

Imagine a room in which everybody wears a name tag. You can call out to anybody in the room by that name. You can't call somebody in another building. A **local network** is such a room.

> **Key term — MAC address:** the name tag of an interface. Six bytes, written in hex: `dc:a6:32:4b:07:1e`. The maker gives it to the hardware. The Pi has two, one for `eth0` and one for `wlan0`.

The box that joins the cables is a **switch**. It reads for which MAC address a frame is meant, and sends it out through the right connector. The "router" at home is usually three devices in one case: a switch, a Wi-Fi access point, and the actual router. The router's turn comes in lesson 8.

These are the 14 bytes of the link header that you stepped over in lesson 1:

```text
 bytes  0        5 6       11 12  13 14 ...
       +----------+----------+------+-----------+
       | to (MAC) |from (MAC)| type | the packet|
       +----------+----------+------+-----------+
```

The type says what is inside; `0x0800` stands for an IPv4 packet. One destination is special. A frame to `ff:ff:ff:ff:ff:ff` goes to everybody in the room. That is a **broadcast**.

## Ask the whole room

Your program wants to reach `192.168.1.23`. The frame needs a MAC address, and the Pi has none for that number. So it does what you would do in a room full of strangers. It asks aloud: "Who has 192.168.1.23?" Everybody hears it. One answers.

> **Key term — ARP:** the Address Resolution Protocol. The question goes to everybody, and the owner of the IP address answers with its MAC address.

The Pi writes the answer down, so that it doesn't have to ask again for every frame. This list is the **neighbour table**.

```visual
file: ask-the-room.html
caption: Count how many devices get each frame. Then ping .99, and watch the card that waits.
text: The Pi, 192.168.1.50, is joined by a switch to a laptop (192.168.1.23), a phone (another address) and a router (192.168.1.1). In the Pi's box you see its neighbour table, which is empty, and a ping that has to wait. You choose the address to ping.
  Ping .23, step 1: the question "Who has .23?" goes to ff:ff:ff:ff:ff:ff. The switch gives a copy to all three devices, and only the laptop has this address.
  Step 2: the laptop answers, in a frame for dc:a6:32:4b:07:1e, the Pi. Phone and router get nothing. The Pi writes into its table: 192.168.1.23 is a4:c3:f0:5d:88:21.
  Step 3: now the ping leaves the Pi, in a frame for a4:c3:f0:5d:88:21, and the switch sends it to the laptop only.
  Step 4: the echo comes back to the Pi. Of the four frames, only the first one went to everybody.
  Ping .99, step 1: the question goes to all three devices again, and none of them has this address.
  Step 2: nobody answers. The table says so for 192.168.1.99, and the Pi itself reports "Destination Host Unreachable". The ping has waited in the Pi the whole time and never left it.
  The picture is a simulation. The four frames with .23 are the ones of the recording below.
```

## Two machines, two kinds of window

From here on your laptop is more than the place where you type. It is the second machine. This module and the later ones use these words:

| The text says | It means |
|---|---|
| SSH window | a terminal that is logged in to the Pi, with the prompt `pi@sentinel`. If the text names no machine, it means this one. In each new one, type `cd ~/course/code` first, unless the text names another folder |
| on the laptop, or `laptop $` | a terminal of the laptop itself, **not** logged in to the Pi. On Windows that is PowerShell |
| `PI-ADDRESS`, `LAPTOP-ADDRESS`, `ROUTER-ADDRESS` | your own three addresses, from the next table |
| `192.168.1.50`, `.23` and `.1` | the same three machines in our practice network. Put your own addresses in their place |
| `pi@sentinel.local` | the way you log in. If you do that by address (module 01), write `pi@PI-ADDRESS` |

Ask each machine for its own address. In an SSH window, `ip -br addr` shows the Pi's, never the laptop's:

| Address | Ask where | Command |
|---|---|---|
| `PI-ADDRESS` | SSH window | `ip -br addr`, in the line of `eth0`, or `wlan0` on Wi-Fi |
| `ROUTER-ADDRESS` | SSH window | `ip route`: the number behind `default via` |
| `LAPTOP-ADDRESS` | on the laptop | Linux: `ip -br addr`. macOS: `ipconfig getifaddr en0`, or `en1` if that prints nothing. Windows: `ipconfig`, the line with "IPv4" |

Leave out a `/24` or the like at the end; lesson 6 explains it. If the laptop shows several addresses, the right one nearly always begins with the same numbers as the Pi's. Write the three down, and look again if one stops working: they can change (lesson 9).

**No laptop that can join in?** Then the text says what to do with the Pi alone. Two SSH windows can play both sides of a conversation, but they can't show you what happens between two machines.

## Watch it

Two tools show it. **ping** sends a small "are you there?" and measures how long the echo takes. **tcpdump** prints the frames that pass an interface.

> **Safety:** Record and probe only your own machines, in your own network. At work, at school or in a café the traffic belongs to others, and recording it may be against the law.

Open two SSH windows, and go to `~/course/code` in both. In the first one, start the recording. It needs `sudo`, because it sees the traffic of all programs:

```text
$ sudo tcpdump -e -n -t -i eth0 arp or icmp
```

| Option | Meaning |
|---|---|
| `-e` | show the link header too |
| `-n` | numbers, no names |
| `-t` | leave out the time |
| `-i eth0` | this interface; on Wi-Fi write `wlan0` |
| `arp or icmp` | only ARP and ICMP. ICMP carries the echoes of ping, and also error messages between machines |

In the second window, ping your laptop once: `ping -c 1 LAPTOP-ADDRESS`. In the practice network:

```text
$ ping -c 1 192.168.1.23
PING 192.168.1.23 (192.168.1.23) 56(84) bytes of data.
64 bytes from 192.168.1.23: icmp_seq=1 ttl=64 time=0.184 ms
```

The recording shows four frames. The lines are long, so we broke them and shortened them with `...`:

```text
dc:a6:32:4b:07:1e > ff:ff:ff:ff:ff:ff, ethertype ARP ...
    Request who-has 192.168.1.23 tell 192.168.1.50
a4:c3:f0:5d:88:21 > dc:a6:32:4b:07:1e, ethertype ARP ...
    Reply 192.168.1.23 is-at a4:c3:f0:5d:88:21
dc:a6:32:4b:07:1e > a4:c3:f0:5d:88:21, ethertype IPv4 ...
    192.168.1.50 > 192.168.1.23: ICMP echo request
a4:c3:f0:5d:88:21 > dc:a6:32:4b:07:1e, ethertype IPv4 ...
    192.168.1.23 > 192.168.1.50: ICMP echo reply
```

The question goes to everybody. The answer comes to the Pi alone. Only then can the ping travel. Stop tcpdump with Ctrl-C.

If you see no ARP lines, the Pi had the answer already. If the laptop doesn't answer the ping, its firewall may ignore pings. Then ping `ROUTER-ADDRESS`, also if you have no laptop. (Don't take `127.0.0.1`: the Pi reaches itself without asking the room.)

## See it in C++

The kernel shows the neighbour table as text, in `/proc/net/arp`. Files like this one have columns with spaces between them, and you will read three of them in this module. `std::istringstream`, from `<sstream>`, turns one line into a small input stream. Then `>>` takes out one column after the other. `demos/neighbours.cpp`:

```cpp
// Prints the kernel's list of neighbours: which IP address has which MAC address.
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>

int main() {
  std::ifstream table("/proc/net/arp");
  std::string line;
  std::getline(table, line);   // the first line holds the column titles

  int count = 0;
  while (std::getline(table, line)) {
    std::istringstream columns(line);
    std::string ip, type, flags, mac, mask, interface;
    columns >> ip >> type >> flags >> mac >> mask >> interface;

    std::cout << std::left << std::setw(17) << ip;
    if (flags == "0x0") {
      std::cout << "asked on " << interface << ", nobody answered\n";
    } else {
      std::cout << mac << "  on " << interface << "\n";
    }
    ++count;
  }
  if (count == 0) std::cout << "no neighbours known yet: ping one\n";
}
```

- The first `getline` reads the titles and throws them away.
- `columns >> ip >> type >> …` skips any number of spaces between two columns. Reading a whole line first and splitting it afterwards has an advantage: a strange line can't push all following lines out of step.
- `flags` tells whether the table has a MAC address. `0x0` means: asked, and nobody answered. Any other value says that there is one, and not how old it is.

## Run it

We pinged the laptop, and then `192.168.1.99`, an address that nobody has:

```text
$ ping -c 1 192.168.1.99
PING 192.168.1.99 (192.168.1.99) 56(84) bytes of data.
From 192.168.1.50 icmp_seq=1 Destination Host Unreachable
```

```text
pi@sentinel:~/course/code $ ./build/m06/neighbours
192.168.1.23     a4:c3:f0:5d:88:21  on eth0
192.168.1.99     asked on eth0, nobody answered
```

Look at who reports "Host Unreachable": `From 192.168.1.50`. That is the Pi itself. No other machine said anything. The question about .99 got no answer, so the packet never left the Pi.

The ready-made command for the same table is `ip neigh`:

```text
$ ip neigh
192.168.1.23 dev eth0 lladdr a4:c3:f0:5d:88:21 REACHABLE
192.168.1.99 dev eth0 FAILED
```

The last word is something that our program leaves out. It says how fresh the note is:

| State | Means |
|---|---|
| `REACHABLE` | the machine has answered, less than about a minute ago |
| `STALE` | an old note. It was right once, and nobody has checked since |
| `DELAY`, `PROBE` | an old note that is being used, and checked again |
| `INCOMPLETE`, `FAILED` | asked, and no answer |

How much is an old note worth? We tried it. The laptop had answered, and then we cut it off and marked its note as `STALE`. A ping got no answer, of course. But its MAC address still stood in the table right after it, now with the state `DELAY`. Only after ten more pings was it gone, and the state was `INCOMPLETE`.

> **Common mistake:** Reading too much into one line. No answer to a ping doesn't mean "switched off": many laptops ignore pings. But a machine has to answer ARP, or nobody in the room could reach it. So look into the neighbour table after a failed ping. The opposite is a mistake as well. A MAC address doesn't mean "switched on", because the table is a notebook. Only `REACHABLE` tells you that the machine was there a moment ago. If you see another state, send ten pings (`ping -c 10`), and look again.

> **Pi 4B limit:** The Pi's two interfaces have two MAC addresses, and usually two IP addresses. To the others in the room, one Pi with cable and Wi-Fi looks like two devices.

> **On the bench:** Run `./build/m06/neighbours` on your Pi. Your router is in the list, and so is the computer you are logged in from, if it is in the same network. Find out which line is which. Then ping an address in your network that nobody has, and look again.

## Check yourself

1. Why does the ARP question go to everybody, and the answer only to one?

<details><summary>Answer</summary>The Pi doesn't know the MAC address yet; that is its question. The one who answers knows whom to answer: the Pi's MAC address stands in the question.</details>

2. You ping the laptop a second time, right after the first. How many frames do you expect in the recording?

<details><summary>Answer</summary>Usually two, the request and the reply. The MAC address is in the neighbour table already. After some time the Pi checks its entries again, and then you see ARP once more.</details>

3. `ping` says "Destination Host Unreachable", and the line begins with your Pi's own address. Did a router lose the packet?

<details><summary>Answer</summary>No. The Pi asked its own local network, and nobody answered. The packet never left.</details>

## Recap

- A frame needs a MAC address. The Pi finds it with an ARP question to everybody.
- The answers stand in the neighbour table: `ip neigh`, or `/proc/net/arp`.
- A machine that ignores pings still answers ARP. But the table keeps old notes: only `REACHABLE` is fresh.

This works for everybody in the room. But how does the Pi know who is in the room at all? For that it calculates, and first you need to see an address the way it does.
