# A house in software: network namespaces

**Where we are.** In module 06 you followed a reading from the Pi through a router to a server, and in module 18 you read packets byte by byte and sent a ping of your own. The router stayed a black box. In this module you open it, and build one: first in C++, then with the Pi itself. For that you need networks to experiment on, and your home network is the wrong place.

## Rooms without doors

Module 06 said that its recordings came from "a small practice network built in software". Now you learn how to make one.

Think of the Pi as a building. So far all programs live in one big hall and share everything: the interfaces `eth0` and `wlan0`, the addresses, the list of routes. Linux can add rooms to the building. Each room has its own interfaces, its own addresses and its own routes. A program in one room cannot see the network of another.

> **Key term — Network namespace:** a separate copy of the whole network part of the kernel. Every process lives in exactly one. The files, the users and the processes are still shared; only the network is separate.

A fresh room has no way out. To connect two of them you need a cable, and that exists in software too.

> **Key term — veth pair:** two interfaces that are tied together. A frame that enters one comes out of the other. Put each end into a different namespace, and the two are connected.

We build this:

```text
   left               mid (router)             right
 +----------+     +------------------+     +----------+
 | eth0     |-----| toleft   toright |-----| eth0     |
 | 10.1.0.2 |     | 10.1.0.1         |     | 10.2.0.2 |
 +----------+     |         10.2.0.1 |     +----------+
                  +------------------+
   network 10.1.0.0/24        network 10.2.0.0/24
```

> **Safety:** Nothing you do inside a namespace touches `eth0` or `wlan0` of the real Pi, so your SSH session is safe. Everything is gone after a restart. This is why we practise here first.

## See it in C++

How does a process get into a room? With one system call. `demos/own_world.cpp` looks around, moves into a new, empty network, and looks around again:

```cpp
// Leaves the network of this machine and enters an empty one, with one system call.
// Needs sudo. Only this process is affected; when it ends, its private network is gone.
#include <net/if.h>
#include <sched.h>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#include "nk/error.hpp"

void look_around(const std::string& when) {
  std::cout << when << "\n";
  // Every process has this link. Its target names the network namespace the process lives in.
  std::cout << "  namespace   " << std::filesystem::read_symlink("/proc/self/ns/net").string() << "\n";

  std::cout << "  interfaces ";
  struct if_nameindex* const list = ::if_nameindex();   // ends with an entry whose index is 0
  if (list == nullptr) nk::throw_errno("if_nameindex");
  for (const auto* entry = list; entry->if_index != 0; ++entry) std::cout << " " << entry->if_name;
  ::if_freenameindex(list);

  std::ifstream routes("/proc/self/net/route");
  std::string line;
  std::getline(routes, line);   // the first line holds the column titles
  int count = 0;
  while (std::getline(routes, line)) ++count;
  std::cout << "\n  routes      " << count << "\n";
}

int main() {
  try {
    look_around("before:");
    if (::unshare(CLONE_NEWNET) < 0) nk::throw_errno("unshare (needs sudo)");
    look_around("after:");
  } catch (const std::system_error& problem) {
    std::cerr << "own_world: " << problem.what() << "\n";
    return 1;
  }
}
```

- `unshare(CLONE_NEWNET)` means: "stop sharing the network with the others". The kernel makes an empty network and moves this process into it.
- `/proc/self/ns/net` is a link. The number in it identifies the namespace. Two processes with the same number are in the same room.
- `if_nameindex` returns a C array that you must give back with `if_freenameindex`.

## Run it

```text
pi@sentinel:~/course/code $ cmake -S m19-pi-router -B build/m19
pi@sentinel:~/course/code $ cmake --build build/m19 -j2
pi@sentinel:~/course/code $ sudo ./build/m19/own_world
before:
  namespace   net:[4026531833]
  interfaces  lo ifb0 ifb1 eth0
  routes      2
after:
  namespace   net:[4026532371]
  interfaces  lo
  routes      0
```

The first two lines build all programs of this module. Stay in `~/course/code` for all five lessons.

This run is from a Linux PC. On the Pi the first list is `lo eth0 wlan0`, and your numbers differ. After the call the process has only its own loopback, and no routes. Run it without `sudo`, and you get `unshare (needs sudo): Operation not permitted`.

> **On the bench:** Run `ip -br addr` before and after `own_world`. Nothing changed for you: only that one process moved out.

## Build the house

The command `ip netns` gives rooms a name, so that they stay when no program is in them. Type these lines once by hand. `-n left` means "do this in the room `left`".

```text
$ sudo ip netns add left
$ sudo ip netns add mid
$ sudo ip netns add right
$ sudo ip link add eth0 netns left type veth \
    peer name toleft netns mid
$ sudo ip link add eth0 netns right type veth \
    peer name toright netns mid
```

A new interface has no address and is switched off. So each end needs two commands:

```text
$ sudo ip -n left addr add 10.1.0.2/24 dev eth0
$ sudo ip -n left link set eth0 up
$ sudo ip -n mid addr add 10.1.0.1/24 dev toleft
$ sudo ip -n mid link set toleft up
```

The same for `toright` with `10.2.0.1/24`, and for `eth0` in `right` with `10.2.0.2/24`. Last, both outer rooms need a default gateway, as your Pi has at home:

```text
$ sudo ip -n left route add default via 10.1.0.1
$ sudo ip -n right route add default via 10.2.0.1
```

That is a lot to type twice. The file `m19-pi-router/demos/rooms.sh` contains the same commands. Read it before you give it to `sudo`; do that with every script. From now on:

```text
$ sudo bash m19-pi-router/demos/rooms.sh kernel   # builds it
$ sudo bash m19-pi-router/demos/rooms.sh down     # removes it
```

## The kernel is already a router

`ip netns exec left COMMAND` runs a command in the room `left`. First ping the near side of `mid`, then the room `right`:

```text
$ sudo ip netns exec left ping -c 1 10.1.0.1
64 bytes from 10.1.0.1: icmp_seq=1 ttl=64 time=0.040 ms
$ sudo ip netns exec left ping -c 2 -W 1 10.2.0.2
2 packets transmitted, 0 received, 100% packet loss, time 1035ms
```

(I left out the other lines of `ping`.) The packet for `right` reaches `mid`, since `mid` is the default gateway of `left`. There it ends. The kernel sees that the receiver is somebody else and throws the packet away. It says nothing to the sender.

That is the normal behaviour of every Linux computer. It is a host, not a router. One number changes it:

```text
$ sudo ip netns exec mid sysctl -w net.ipv4.ip_forward=1
net.ipv4.ip_forward = 1
$ sudo ip netns exec left ping -c 1 10.2.0.2
64 bytes from 10.2.0.2: icmp_seq=1 ttl=63 time=0.041 ms
```

> **Key term — ip_forward:** the switch that turns a Linux computer into a router. In module 18 you read a kernel setting with `sysctl`; `-w` writes one. This one is also the file `/proc/sys/net/ipv4/ip_forward`. Each namespace has its own. On the Pi it is 0 after every start unless something sets it. A new room begins with the value that the Pi itself has at that moment; `rooms.sh` sets it to 0 for you.

Look at the two answers again. The first said `ttl=64`, the second `ttl=63`. Something was counted down on the way. That is part of the next lesson.

> **Pi 4B limit:** A router needs a foot in at least two networks. The Pi 4B has exactly two: one Ethernet connector and one Wi-Fi radio. That is enough, and in lesson 5 we use both. But it leaves no third way in. If you break the one that carries your SSH session, you are locked out, and this board has no screen on your desk. Rehearse in rooms, then change the real thing.

> **Common mistake:** Running a command in the wrong room. `sudo sysctl -w net.ipv4.ip_forward=1` without `ip netns exec mid` succeeds, and it turns the real Pi into a router. Look at the start of the line before you press Enter.

## Check yourself

1. In `left`, `ping 10.2.0.1` works even while `ip_forward` is 0. Why?

<details><summary>Answer</summary>10.2.0.1 is an address of <code>mid</code> itself. The packet has arrived, although it came in through the other interface. Nothing must be forwarded.</details>

2. You start a web server in `right` on port 80. A web server is running on the real Pi, also on port 80. Is that a conflict?

<details><summary>Answer</summary>No. Ports belong to a network namespace, and the two servers are in different ones.</details>

3. After `sudo ip netns add left`, somebody runs `sudo ip netns exec left ping 192.168.1.1`, the address of the home router. Why does it fail, although the Pi itself reaches it?

<details><summary>Answer</summary>The new room has no interface except a loopback that is switched off, and no routes. The Pi's <code>eth0</code> and <code>wlan0</code> are in another namespace.</details>

## Recap

- A network namespace is a private set of interfaces, addresses and routes. `unshare(CLONE_NEWNET)` makes one, `ip netns` gives it a name.
- A veth pair is a cable in software; its two ends can be in two namespaces.
- With `ip_forward` at 1, the kernel passes packets on that are meant for others.

`mid` now forwards, but on what grounds does it choose the interface? And why is the TTL one lower? Both questions have short answers that you will soon write in C++.
