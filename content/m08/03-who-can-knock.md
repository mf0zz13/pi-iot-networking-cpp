# Who can knock? Loopback, one address, or everybody

**Where we are.** You can claim a port (lesson 1) and answer callers (lesson 2). Both demos used the address 127.0.0.1, so only programs on the Pi itself could call. To control the breadboard from your laptop, that has to change. The change is one word long, and it is the most security-relevant word in this module.

## A house with several doors

A house can have a front door to the street, a back door to the garden, and doors between its rooms. The port number is the name on the bell. The *bind address* decides at which door that bell is mounted.

Your Pi 4B has at least three such doors:

```text
                 +-----------------------+
  cable ---------| eth0   192.168.1.50   |
                 |                       |
  Wi-Fi  - - - - | wlan0  192.168.1.61   |
                 |                       |
   programs      | lo     127.0.0.1      |
   on the Pi ----|                       |
                 +-----------------------+
```

See your own with `ip -br addr`. The addresses will differ, and an interface you do not use has none.

| You bind to | Who can connect | Use it for |
|---|---|---|
| `127.0.0.1` | programs on this Pi | the default; anything not finished or not protected |
| one address of the Pi, e.g. `192.168.1.50` | whoever dials exactly that address | a service meant for one network |
| `0.0.0.0` | whoever can reach *any* address of the Pi | a service meant for everyone nearby |
| an address the Pi does not have | nobody: `bind()` fails | |

> **Key term — 0.0.0.0:** as a bind address, "every IPv4 address this machine has, now and later". It is not an address you give to a client. Clients need one of the real ones.

> **Pi 4B limit:** The board has exactly one Ethernet and one Wi-Fi interface, and both may be active at once. `0.0.0.0` opens the port on both. Binding to the address of `eth0` offers less: callers must dial that one address. It is still a filter on the *address*, not on the cable: a caller who comes in over Wi-Fi and dials the address of `eth0` is let in. So do not treat it as a wall. It also has a price. Your router may hand out a different address tomorrow, and then `bind()` fails at start-up. That is why a device usually binds `0.0.0.0` and protects the service itself.

## What you risk with 0.0.0.0

Say it plainly. The servers in this module have **no password and no encryption**. If you bind one to `0.0.0.0`:

- **Anyone on your network can use it.** That includes visitors on your Wi-Fi, the television, and a cheap light bulb that someone else has taken over. Your server cannot tell them apart from you.
- **Anyone on the path can read it and change it.** The bytes travel as plain text.
- **The peer address proves nothing.** It says where a connection comes from, not who is behind it.

With three LEDs the damage is a funny evening. With a door lock it would not be. The habits are the same, so practise them now:

1. The default is `127.0.0.1`. Opening up needs a deliberate extra argument.
2. Open up only in your own home network, only while you are testing. Then stop the server.
3. Never set up **port forwarding** to it. That is the router setting that lets the whole internet in. A forwarded port gets its first strangers quickly, because machines scan for open ports all day.
4. Never open it in a café, a school or an office network.

> **Safety:** Real protection has two parts: encryption, and proof of who is calling. Both come in module 16 with TLS. Until then, an open port is an open port.

There is a safe way to reach a loopback server from your laptop today. SSH already encrypts and already knows you:

```text
laptop$ ssh -L 5050:127.0.0.1:5050 pi@sentinel.local
```

While this session is open, port 5050 on your *laptop* leads through SSH to `127.0.0.1:5050` as seen from the Pi. The server still listens on loopback only.

```text
 laptop                              Pi
 nc 127.0.0.1 5050 --> ssh ======> sshd --> 127.0.0.1:5050
                        encrypted
```

## See it in C++

`demos/who_can_knock.cpp` takes the bind address from the command line. It also asks a new question: at which of our doors did this visitor arrive?

```cpp
// Listens on the address you name, waits for one visitor, and tells how they got in.
//   who_can_knock ADDRESS PORT
#include <sys/socket.h>

#include <cstdint>
#include <iostream>
#include <string>

#include "nk/address.hpp"
#include "nk/error.hpp"
#include "nk/tcp.hpp"
#include "nk/unique_fd.hpp"

int main(int argc, char** argv) {
  if (argc != 3) {
    std::cerr << "usage: who_can_knock ADDRESS PORT\n";
    return 2;
  }
  try {
    const auto port = static_cast<std::uint16_t>(std::stoi(argv[2]));
    // resolve() from module 07 also turns text such as "0.0.0.0" into a socket address.
    const nk::SocketAddress address = nk::resolve(argv[1], port, SOCK_STREAM).front();

    const nk::UniqueFd listener(::socket(address.family(), SOCK_STREAM | SOCK_CLOEXEC, 0));
    if (!listener) nk::throw_errno("socket");
    if (::bind(listener.get(), address.data(), address.length) < 0) {
      nk::throw_errno("bind " + address.to_string());
    }
    if (::listen(listener.get(), 64) < 0) nk::throw_errno("listen");
    std::cout << "listening on " << address.to_string() << std::endl;

    nk::SocketAddress peer;
    peer.length = sizeof peer.storage;
    const nk::UniqueFd client(::accept4(listener.get(), reinterpret_cast<sockaddr*>(&peer.storage),
                                        &peer.length, SOCK_CLOEXEC));
    if (!client) nk::throw_errno("accept");

    // The listener may be bound to "every address", but a conversation always has exactly one
    // address on our side: the one that this visitor dialled.
    nk::SocketAddress ours;
    ours.length = sizeof ours.storage;
    if (::getsockname(client.get(), reinterpret_cast<sockaddr*>(&ours.storage), &ours.length) < 0) {
      nk::throw_errno("getsockname");
    }
    std::cout << "visitor " << peer.to_string() << " dialled " << ours.to_string() << "\n";
    nk::send_all(client.get(), nk::as_bytes("You got in through " + ours.to_string() + "\n"));
  } catch (const std::exception& problem) {
    std::cerr << "who_can_knock: " << problem.what() << "\n";
    return 1;
  }
}
```

The lines that matter:

- `nk::resolve(argv[1], port, SOCK_STREAM).front()` replaces the hand-filled `sockaddr_in`. In module 07 you used `resolve()` for the *other* side's address. It is equally happy to turn `"0.0.0.0"` into a struct for our own side. One address is enough here, so we take the first.
- `address.family()` goes into `socket()`, so an IPv6 address would work too.
- `bind(..., address.data(), address.length)` needs no cast, because `SocketAddress` hides it.
- The error text includes `address.to_string()`. "bind 192.168.1.99:5050: …" shows a typing mistake at once.
- `getsockname()` is called on the *conversation*, not on the listener. The listener may say `0.0.0.0`. The conversation has one definite address on our side.

## Run it

Start it on loopback and try to reach it through the Pi's network address. Replace `192.168.1.50` with yours, from `hostname -I`:

```text
pi@sentinel:~/course/code $ ./build/m08/who_can_knock 127.0.0.1 5051
listening on 127.0.0.1:5051
```

In a second window on the Pi (this output comes from a test machine; the addresses are changed to match the picture):

```text
$ nc -v -N 192.168.1.50 5051 </dev/null
nc: connect to 192.168.1.50 port 5051 (tcp) failed: Connection refused
$ nc -N 127.0.0.1 5051 </dev/null
You got in through 127.0.0.1:5051
```

"Refused" even though both ends are the same machine. The bell is mounted at the loopback door only.

Now all doors, on the next port. The program serves one visitor and ends, and a port that was just used may be blocked for a minute (lesson 4). In the second window, dial `nc -N 192.168.1.50 5052 </dev/null` this time:

```text
pi@sentinel:~/course/code $ ./build/m08/who_can_knock 0.0.0.0 5052
listening on 0.0.0.0:5052
visitor 192.168.1.50:35728 dialled 192.168.1.50:5052
```

And an address that is not ours:

```text
$ ./build/m08/who_can_knock 192.168.1.99 5053
who_can_knock: bind 192.168.1.99:5053: Cannot assign requested address
```

> **Common mistake:** The server runs, `nc` on the Pi works, and the laptop gets "Connection refused". Nine times out of ten the server listens on 127.0.0.1. Check with `ss -ltn`: the `Local Address` column shows `127.0.0.1:5050` or `0.0.0.0:5050`. If the laptop gets *no answer* instead of "refused", look for a wrong address or a firewall.

> **On the bench:** Run `who_can_knock 0.0.0.0 5054` on the Pi, and call it from your laptop with `nc 192.168.1.50 5054`. The Pi prints your laptop's address, and the program ends. If the Pi uses cable and Wi-Fi together, start it again on port 5055, call the other address, and compare what "dialled" says.

## Check yourself

1. Your server will be used only by another program on the same Pi. Which bind address?
<details><summary>Answer</summary>127.0.0.1. Nothing outside has any business with it, so nothing outside should be able to try.</details>

2. `ss -ltn` shows `0.0.0.0:5050`. A client connects. What does `getsockname()` return for the conversation?
<details><summary>Answer</summary>The address that the client dialled, for example 192.168.1.50:5050. Only the listener stands for every address.</details>

3. "My router uses NAT, so 0.0.0.0 is safe." What is wrong with that?
<details><summary>Answer</summary>NAT may keep strangers on the internet out. It does nothing about devices inside your network: guests, a hacked gadget, anyone who knows the Wi-Fi password.</details>

## Recap

- The bind address decides who can knock: `127.0.0.1` for this machine, `0.0.0.0` for everyone who can reach it.
- No password and no encryption means: home network only, short, never forwarded. An SSH tunnel is the safe alternative.
- "Connection refused" from the laptop usually means that the server listens on loopback.

You will now start and stop servers many times a day. The next lesson is about the error message that this habit produces.
