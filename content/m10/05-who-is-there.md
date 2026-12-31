# Who is there? Broadcast, multicast and discovery

**Where we are.** You can ask a question over UDP and survive loss. But every command so far began with an address, and in module 09 the hub had to know the Pi's address as well. Your router hands out addresses (DHCP, module 06), and tomorrow the Pi may have another one. A device that you ship cannot ask its owner for an IP address. It has to be found.

## Calling into the corridor

You are looking for a colleague in a building, and you do not know the room. You step into the corridor and call: "Is Kim here?" Everybody hears it. One person answers, and now you know the room and can go there.

TCP cannot call into a corridor, because a connection has exactly two ends. A datagram can have many receivers.

| | Unicast | Broadcast | Multicast |
|---|---|---|---|
| Goes to | one machine | every machine in the local network | the machines that joined a group |
| Address | `192.168.1.50` | `192.168.1.255`, or `255.255.255.255` | `224.0.0.0` to `239.255.255.255` |
| Sender needs | nothing special | permission: `SO_BROADCAST` | nothing special |
| Receiver needs | `bind` | `bind` to `0.0.0.0` | `bind` to `0.0.0.0` and a membership |
| Passes your router | yes | no | no, unless somebody sets it up |

> **Key term — broadcast:** one datagram for every machine in the local network. The address is the last one of the subnet. Your `Cidr::broadcast()` from module 06 calculates it.

> **Key term — multicast group:** an address that belongs to no machine. Programs join it, and the network delivers what is sent to it to all members.

Broadcast is the loud version. Every machine has to take each datagram out of its network card and look at it, even the printer. Multicast lets machines that are not interested skip it early. That is why newer protocols use multicast, and so do we.

Our group is `239.255.42.42`. Addresses that begin with 239 are set aside for private use inside an organisation, similar to `192.168.…` for ordinary addresses. The last three numbers are our own choice.

You have used multicast since module 01. `sentinel.local` is found because your laptop asks a group, `224.0.0.251`, "who is sentinel.local?", and the Pi answers.

## The two halves of a membership

```text
     sentinel              laptop            printer
  member of group       member of group      not a member
        ^                    ^                   X
        |                    |                   |
  ======+====================+===================+=====
        ^     datagram to 239.255.42.42:7060
        |
     sender (does not have to be a member)
```

A receiver has to do two things, and forgetting one is the classic multicast bug:

1. **Join the group** with the socket option `IP_ADD_MEMBERSHIP`. This tells the kernel, and through it the network, that this machine wants the datagrams.
2. **Bind to the port on `0.0.0.0`.** A socket bound to `127.0.0.1` or `192.168.1.50` only takes datagrams that were sent to *that* address. A datagram to the group was sent to `239.255.42.42`.

```visual
file: who-hears.html
caption: One datagram, three kinds of address. Who hears it?
text: Three machines are on one network: sentinel and laptop are members of the group, the printer is not. A sender, which need not be a member, sends one datagram. You choose the kind of address. First the datagram travels to the network cards: a unicast datagram only to that of sentinel, the other two kinds to all three. Then each machine decides.
  Unicast, to 192.168.1.50: only sentinel hears it, because that is its address. It is not for the laptop or the printer, member or not.
  Broadcast, to 192.168.1.255: sentinel and laptop hear it. The printer has to take it out of its network card and look at it, although no program there wants it.
  Multicast, to 239.255.42.42: sentinel and laptop hear it, because they are members. The printer can skip it early.
  You can also start a listener on the printer. It does two things: it binds to the port on 0.0.0.0, and it joins the group. The first is enough to hear the broadcast datagram. The multicast datagram needs both. The unicast datagram still goes to sentinel alone.
  The picture is a simulation and not a recording.
```

One socket per port is our rule since lesson 1. With groups, other programs break it for a good reason. Suppose two sockets on the Pi both set `SO_REUSEADDR`, bind to the same port on `0.0.0.0` and join the group. Who gets a datagram then depends on the address that it was sent to:

| Sent to | Who gets it |
|---|---|
| the Pi's own address | only the socket that was bound last, as in lesson 1 |
| the broadcast address | both, each its own copy |
| the group | both, each its own copy |

Our devices will accept questions to the group and to their own address. With two listeners on one port, the one bound first would still hear the first kind, but never the second. So we stay with the rule and give each kind of listener its own port.

> **Pi 4B limit:** The Pi has two network interfaces, a cable and Wi-Fi. A membership belongs to **one** of them, and so does sending: a datagram to a group leaves through one interface only. If you do not choose, the kernel takes the one its routes prefer, normally the cable if both are connected. That is why the join takes a second address, *our own* address on the interface that we want. If a Pi with two connections "cannot be found", look here first.

## See it in C++

One program for both ways. The listener hears both.

```cpp
// One datagram, many receivers: broadcast and multicast.
//   to_everyone listen [OWN-ADDRESS]                  hears both; Ctrl-C ends it
//   to_everyone broadcast BROADCAST-ADDRESS TEXT
//   to_everyone multicast TEXT [OWN-ADDRESS]
// OWN-ADDRESS chooses the interface. Without it, the kernel's routes decide.
#include <netinet/in.h>
#include <sys/socket.h>

#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>

#include "nk/address.hpp"
#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/ipv4.hpp"
#include "nk/unique_fd.hpp"

const std::string group = "239.255.42.42";
constexpr std::uint16_t port = 7060;

nk::UniqueFd open_socket() {
  nk::UniqueFd fd(::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0));
  if (!fd) nk::throw_errno("socket");
  return fd;
}

in_addr to_in_addr(const std::string& text) {
  const auto address = nk::Ipv4Addr::parse(text);
  if (!address) throw std::invalid_argument(text + " is not an IPv4 address");
  return in_addr{htonl(address->value)};
}

void send(int fd, const std::string& address, const std::string& text) {
  const nk::SocketAddress to = nk::resolve(address, port, SOCK_DGRAM).front();
  const std::string what = "send to " + to.to_string();   // before the call: it may change errno
  if (::sendto(fd, text.data(), text.size(), 0, to.data(), to.length) < 0) nk::throw_errno(what);
  std::cout << "sent to " << to.to_string() << "\n";
}

void listen(const std::string& own_address) {
  const nk::UniqueFd fd = open_socket();
  // 0.0.0.0: accept datagrams whatever address they were sent to, also a group or broadcast one.
  const nk::SocketAddress all = nk::resolve("0.0.0.0", port, SOCK_DGRAM).front();
  const std::string what = "bind " + all.to_string();
  if (::bind(fd.get(), all.data(), all.length) < 0) nk::throw_errno(what);

  ip_mreq membership{};
  membership.imr_multiaddr = to_in_addr(group);
  membership.imr_interface = to_in_addr(own_address);
  if (::setsockopt(fd.get(), IPPROTO_IP, IP_ADD_MEMBERSHIP, &membership, sizeof membership) < 0) {
    nk::throw_errno("join " + group);
  }
  std::cout << "listening on port " << port << ", member of " << group << std::endl;

  while (true) {
    nk::Bytes buffer(1500);
    nk::SocketAddress from;
    from.length = sizeof from.storage;
    const ssize_t n = ::recvfrom(fd.get(), buffer.data(), buffer.size(), 0,
                                 reinterpret_cast<sockaddr*>(&from.storage), &from.length);
    if (n < 0) nk::throw_errno("recvfrom");
    std::cout << from.to_string() << " says:\n"
              << nk::hexdump(nk::ByteView(buffer).first(static_cast<std::size_t>(n))) << std::flush;
  }
}

void broadcast(const std::string& address, const std::string& text) {
  const nk::UniqueFd fd = open_socket();
  try {
    send(fd.get(), address, text);
  } catch (const std::system_error& refused) {
    std::cout << "without permission: " << refused.what() << "\n";
  }
  const int on = 1;
  if (::setsockopt(fd.get(), SOL_SOCKET, SO_BROADCAST, &on, sizeof on) < 0) {
    nk::throw_errno("SO_BROADCAST");
  }
  send(fd.get(), address, text);
}

void multicast(const std::string& text, const std::string& own_address) {
  const nk::UniqueFd fd = open_socket();
  // A sender does not have to join. It only chooses the interface.
  const in_addr interface = to_in_addr(own_address);
  if (::setsockopt(fd.get(), IPPROTO_IP, IP_MULTICAST_IF, &interface, sizeof interface) < 0) {
    nk::throw_errno("IP_MULTICAST_IF");
  }
  send(fd.get(), group, text);
}

int main(int argc, char** argv) {
  const std::string mode = argc > 1 ? argv[1] : "";
  try {
    if (mode == "listen" && argc <= 3) {
      listen(argc > 2 ? argv[2] : "0.0.0.0");
    } else if (mode == "broadcast" && argc == 4) {
      broadcast(argv[2], argv[3]);
    } else if (mode == "multicast" && (argc == 3 || argc == 4)) {
      multicast(argv[2], argc > 3 ? argv[3] : "0.0.0.0");
    } else {
      std::cerr << "usage: to_everyone listen [OWN] | broadcast ADDRESS TEXT | multicast TEXT [OWN]\n";
      return 2;
    }
  } catch (const std::exception& problem) {
    std::cerr << "to_everyone: " << problem.what() << "\n";
    return 1;
  }
}
```

- `ip_mreq` is the struct for a membership: the group, and our own address on the chosen interface. `0.0.0.0` means "you choose". Both are in network byte order, hence `htonl`, as with `sin_addr` in module 07.
- `broadcast` tries without permission first, so that you see the error. `SO_BROADCAST` is a safety catch. It should not be possible to disturb the whole network with a typing mistake in an address.
- `multicast` needs no permission. `IP_MULTICAST_IF` chooses the interface for sending. It takes an address and not a name such as `eth0`.
- The listener prints a hexdump and not the text. What strangers send could contain characters that change your terminal.

## Run it

Start `./build/m10/to_everyone listen` on the Pi and, if you have a second Linux machine, there as well. Then send from the Pi. Use your own broadcast address; `ip -br addr` and your `lab_subnet` from module 06 give it to you.

```text
pi@sentinel:~/course/code $ ./build/m10/to_everyone broadcast 192.168.1.255 "hello broadcast"
without permission: send to 192.168.1.255:7060: Permission denied
sent to 192.168.1.255:7060
pi@sentinel:~/course/code $ ./build/m10/to_everyone multicast "hello group"
sent to 239.255.42.42:7060
```

Two sends, and **both** machines in the practice network print the same:

```text
listening on port 7060, member of 239.255.42.42
192.168.1.50:33474 says:
0000  68 65 6c 6c 6f 20 62 72  6f 61 64 63 61 73 74     |hello broadcast|
192.168.1.50:36662 says:
0000  68 65 6c 6c 6f 20 67 72  6f 75 70                 |hello group|
```

The sender knew neither address. The listeners, on the other hand, now know the sender's: it is on every envelope. That one fact carries the whole of discovery.

On the wire, seen with `sudo tcpdump -n -t -e -i eth0 udp port 7060` (shortened):

```text
… > ff:ff:ff:ff:ff:ff, … 192.168.1.50.33474 > 192.168.1.255.7060: UDP, length 15
… > 01:00:5e:7f:2a:2a, … 192.168.1.50.36662 > 239.255.42.42.7060: UDP, length 11
```

`ff:ff:ff:ff:ff:ff` is the MAC address of everybody; you met it with ARP in module 06. A group gets its own MAC address, made from the lower part of the group address, so that a network card can sort it out without waking the processor.

> **Common mistake:** `join 239.255.42.42: No such device`. The Pi has no default route, usually because the network is not up yet, and the kernel cannot choose an interface. Wait for the network, or pass your own address.

## Building discovery from it

A discovery protocol has two movements, and real ones use both:

```text
 "Who is there?"                 "Here I am!"

 finder       devices            device       listeners
   |--group---> o o o              |--group---> o o o
   |<--unicast-- o                 |
   |<--unicast---- o               |  (at the start, and
                                   |   when a button is pressed)
```

Four design decisions, all from this module:

- **Ask the group, answer to one.** The answer goes to the address that the question came from. Nobody else needs it.
- **Ask several times.** Datagrams get lost, and on Wi-Fi it hits groups harder: an ordinary Wi-Fi frame is confirmed and repeated by the radio itself, but a frame from the access point to a group is not. Repeats need an id, and the finder must count a device once even if it answers three times.
- **Collect until the time is up.** With one server you can stop at the first answer. Here you do not know how many devices exist.
- **Take the address from the envelope and the port from the message.** The device may not know which of its addresses the finder can reach. The envelope shows one that works.

> **Safety:** Anybody in the network can answer "I am sentinel". Discovery tells you where to knock, not who opens. Proof of identity comes with TLS in module 16. Until then, use it in your own network, and do not send secrets to an address found this way.

> **On the bench:** Run `ip maddr show eth0` (or `wlan0`) while the listener runs and again after you stopped it. The line `inet 239.255.42.42` appears and disappears. The membership ends when the socket is closed.

## Check yourself

1. A program joins the group but binds to `192.168.1.50`. Does it hear `hello group`?

<details><summary>Answer</summary>No. The datagram was sent to 239.255.42.42, and the socket only takes what was sent to 192.168.1.50. Bind to 0.0.0.0.</details>

2. Can you find a Pi at a friend's house with a multicast question from your own?

<details><summary>Answer</summary>No. Multicast and broadcast stay in the local network; your router does not pass them on. A device that should be reached from outside must connect outwards, as you saw in module 06.</details>

3. Why must a finder not stop at the first answer?

<details><summary>Answer</summary>There may be more devices. The only sign that all have answered is that time has passed, and even that is not a proof.</details>

## Recap

- Broadcast reaches everybody and needs `SO_BROADCAST`. Multicast reaches the members of a group.
- To receive from a group: bind to `0.0.0.0` and join, on the right interface.
- Discovery is a question to the group, answers to one address, an id, several rounds and a deadline.

In the tutorial you build the "Here I am!" half with your button. In the lab comes the other half.
