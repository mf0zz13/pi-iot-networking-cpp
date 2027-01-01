# Who can knock?

**Where we are.** Your server takes visitors (lesson 4), but they all sat on the Pi itself. We always wrote 127.0.0.1 into the form for `bind`, and never asked why. That address decides who can get to your door at all. It is one line in the program, and the one with the largest consequences in this module.

## A house with several entrances

A house may have an entrance from the street, one from the garden, and doors between its rooms. You decide at which entrance your bell hangs. Whoever comes in by another one doesn't find it.

Your Pi has at least three such entrances:

```text
                +-------------------------+
 cable ---------| eth0     192.168.1.50   |
                |                         |
 Wi-Fi  - - - - | wlan0    192.168.1.61   |
                |                         |
 programs on    |                         |
 the Pi --------| lo       127.0.0.1      |
                +-------------------------+
```

The address in the form for `bind` says where the bell hangs:

| Bound to | Who gets through |
|---|---|
| `127.0.0.1` | programs on the Pi itself |
| `192.168.1.50`, an address of the Pi | whoever dials exactly this address |
| `0.0.0.0` | whoever reaches the Pi at *any* of its addresses |
| an address that the Pi doesn't have | nobody: `bind` fails |

So an entrance is an **address**, and not a cable. When a call arrives, the kernel compares the address that was dialled with the one in your `bind`. For the addresses that the Pi has in the network, it doesn't ask which way the call has come. Only 127.0.0.1 is different: it is for calls inside the Pi, and the kernel throws away a packet for it that comes from outside.

> **Key term — 0.0.0.0:** in `bind` it means "every IPv4 address of this machine, now and later". It isn't the address of your Pi, and a visitor from outside needs a real one. (Linux lets you dial it all the same, and then it means "this machine here". On the Pi, `nc 0.0.0.0 5050` gets through to 127.0.0.1. On the laptop it calls the laptop. So a success with it says nothing about your network.)

The address belongs to what is taken, too. Two servers can both have port 5050, if one is bound to 127.0.0.1 and the other to 192.168.1.50. They hang at different entrances. But `0.0.0.0` stands for all of them. If anybody listens at port 5050 anywhere on the Pi, `bind` refuses `0.0.0.0:5050` with "Address already in use".

## See it in C++

`demos/who_can_knock.cpp` takes the address from the command line. And it asks a new question: which address has this visitor dialled?

```cpp
// Opens a door at the address you name, and tells how each visitor got in. Ctrl-C ends it.
//   who_can_knock ADDRESS PORT          for example: who_can_knock 0.0.0.0 5050
#include <sys/socket.h>

#include <cstdint>
#include <exception>
#include <iostream>
#include <string>

#include "door.hpp"   // for parse_number
#include "nk/address.hpp"
#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/tcp.hpp"

// open_door with an address of any family, made by resolve() from module 07.
nk::UniqueFd open_at(const nk::SocketAddress& address) {
  const std::string what = "bind " + address.to_string();   // before the call: it may change errno
  nk::UniqueFd fd(::socket(address.family(), SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!fd) nk::throw_errno("socket");
  const int on = 1;   // lesson 9
  if (::setsockopt(fd.get(), SOL_SOCKET, SO_REUSEADDR, &on, sizeof on) != 0) {
    nk::throw_errno("SO_REUSEADDR");
  }
  if (::bind(fd.get(), address.data(), address.length) != 0) nk::throw_errno(what);
  if (::listen(fd.get(), 64) != 0) nk::throw_errno("listen");
  return fd;
}

// The address and the port on our side of a socket. (From lesson 2.)
nk::SocketAddress own_address(int fd) {
  nk::SocketAddress address;
  address.length = sizeof address.storage;
  if (::getsockname(fd, reinterpret_cast<sockaddr*>(&address.storage), &address.length) != 0) {
    nk::throw_errno("getsockname");
  }
  return address;
}

int main(int argc, char** argv) {
  if (argc != 3) {
    std::cerr << "usage: who_can_knock ADDRESS PORT\n";
    return 2;
  }
  try {
    const auto port = static_cast<std::uint16_t>(parse_number(argv[2], 0, 65535));
    const nk::SocketAddress address = nk::resolve(argv[1], port, SOCK_STREAM).front();
    const nk::UniqueFd door = open_at(address);
    std::cout << "open at " << own_address(door.get()).to_string() << std::endl;   // also right for port 0

    while (true) {
      nk::SocketAddress peer;
      peer.length = sizeof peer.storage;
      const nk::UniqueFd visitor(::accept4(door.get(), reinterpret_cast<sockaddr*>(&peer.storage),
                                           &peer.length, SOCK_CLOEXEC));
      if (!visitor) nk::throw_errno("accept");

      // Our side of THIS conversation: the address at which the visitor came in.
      const nk::SocketAddress ours = own_address(visitor.get());
      std::cout << peer.to_string() << " has dialled " << ours.to_string() << std::endl;
      nk::send_all(visitor.get(), nk::as_bytes("I see you as " + peer.to_string() + "\n"));
    }
  } catch (const std::exception& problem) {
    std::cerr << "who_can_knock: " << problem.what() << "\n";
    return 1;
  }
}
```

- `nk::resolve(...).front()` is your function from module 07. There it made the form for the *other* side. It does the same for ours, and it takes IPv4 and IPv6. `address.family()` goes into `socket`, so that the socket fits.
- `address.data()` and `address.length` go into `bind`. You need no cast and no `htons`.
- The text `what` comes first. `address.to_string()` calls the C library, and that may change `errno`, also when all goes well. If you wrote `nk::throw_errno("bind " + address.to_string())` *after* the failure, C++ would make the text first and read `errno` afterwards. We tried it with a library that does change `errno`. A port that was taken was then reported as "Inappropriate ioctl for device".
- `own_address` is called twice. On the door it tells where the server is really open, also if you ask for port 0. On the *conversation* it tells at which address this visitor came in. The door may stand for every address. A conversation has exactly one.

## Run it

First with the address that you know. The visitors come from the Pi (B) and from the laptop. This is our practice network, and on your Pi the addresses are different. (Without a laptop, leave out its line. The two calls from B show the difference, too.)

```text
pi@sentinel:~/course/code $ ./build/m08/who_can_knock 127.0.0.1 5050
open at 127.0.0.1:5050
```

```text
B:      $ nc -d 127.0.0.1 5050
        I see you as 127.0.0.1:57658
B:      $ nc -d -v 192.168.1.50 5050
        nc: connect to 192.168.1.50 port 5050 (tcp) failed: Connection refused
laptop: $ nc -d -v 192.168.1.50 5050
        nc: connect to 192.168.1.50 port 5050 (tcp) failed: Connection refused
```

Look at the second one. The visitor sits on the *same machine* and is refused, because they dialled another address.

End the server with Ctrl-C. Next we open all the entrances.

> **Safety:** The next command lets everybody in your network knock at this door. Do it only in your own home network, and never in a café, at school or at work. Stop the server when you have looked. And never set up port forwarding to it in your router: machines all over the internet look for open ports, day and night.

The same three visitors get in now:

```text
pi@sentinel:~/course/code $ ./build/m08/who_can_knock 0.0.0.0 5050
open at 0.0.0.0:5050
127.0.0.1:60932 has dialled 127.0.0.1:5050
192.168.1.50:53824 has dialled 192.168.1.50:5050
192.168.1.23:34722 has dialled 192.168.1.50:5050
```

The third line is your laptop, and it is the first visitor from outside. And no line says `0.0.0.0`: each conversation has the address that its visitor has dialled.

Stop this server with Ctrl-C. Now bind to one address of the Pi, and call twice from window B. (Your network can reach this server as well, so the Safety box still holds.)

```text
pi@sentinel:~/course/code $ ./build/m08/who_can_knock 192.168.1.50 5050
open at 192.168.1.50:5050
192.168.1.50:50542 has dialled 192.168.1.50:5050
```

```text
B:      $ nc -d 192.168.1.50 5050
        I see you as 192.168.1.50:50542
B:      $ nc -d -v 127.0.0.1 5050
        nc: connect to 127.0.0.1 port 5050 (tcp) failed: Connection refused
```

Neither call has touched a cable. Packets from the Pi to itself stay inside and come in at `lo`, also those to 192.168.1.50 (`ip route get 192.168.1.50` says `dev lo`). So both came the same way. Only the dialled address was different, and it alone decided.

Stop this one, too. The last server gets an address that belongs to somebody else:

```text
$ ./build/m08/who_can_knock 192.168.1.99 5050
who_can_knock: bind 192.168.1.99:5050: Cannot assign requested address
```

That is `EADDRNOTAVAIL`, the third error of `bind` beside the two from lesson 1: this machine doesn't have the address.

> **Common mistake:** The server runs, `nc` on the Pi gets through, and the laptop gets "Connection refused". Nearly always the server is bound to 127.0.0.1. `ss -tln` shows it in the column `Local Address`. If the laptop gets *no answer* in place of "refused", it is something else: a wrong address, or a firewall.

## What you give away with 0.0.0.0

The servers of this module have **no password and no encryption**. With `0.0.0.0` that means:

- Everybody in your network can use them: guests, the television, a cheap lamp that somebody else has taken over. Your server can't tell them from you.
- Whoever sits on the way can read every byte, and change it.
- The visitor's address proves nothing. It says where a call comes from. It doesn't say who is calling.

With three LEDs the damage is a funny evening. With a door lock it wouldn't be. The habits are the same, so begin with them now: `0.0.0.0` only at home, only while you are trying something, and never with a port forwarding. Real protection comes in module 16, with TLS.

> **Pi 4B limit:** The Pi has a cable and a radio, and with `0.0.0.0` the bell hangs at both. Binding to one address looks like the careful middle way, but it has two weak points. It is no wall between the cable and the Wi-Fi, because only the dialled address counts. And your router may give the Pi another address tomorrow (module 06, lesson 9). Then `bind` fails at the next start. So a device usually takes `0.0.0.0` and protects the service itself.

> **On the bench:** Run `who_can_knock 0.0.0.0 5050` on your Pi, and call it from your laptop with `nc -d PI-ADDRESS 5050` (on Windows `ncat PI-ADDRESS 5050`). If the Pi uses cable and Wi-Fi at the same time, call both addresses, and compare what "dialled" says. Then stop the server.

## Check yourself

1. A program on the Pi collects readings from another program on the same Pi. Which address do you bind to?

<details><summary>Answer</summary>127.0.0.1. Nobody outside has any business there, and so nobody should be able to try.</details>

2. `ss -tln` shows `0.0.0.0:5050`. A visitor comes, and you call `getsockname` on the conversation. What do you get?

<details><summary>Answer</summary>The address that the visitor has dialled, for example 192.168.1.50:5050. Only the door stands for all of them.</details>

3. "My router does NAT, so nobody gets in anyway." What does that forget?

<details><summary>Answer</summary>Everybody who is in the house already. NAT usually stops calls from the internet, because the router doesn't know where to put them. That is a side effect and no guard: a port forwarding makes a hole in it, and IPv6 works without NAT. And it does nothing about guests and infected gadgets in your own network.</details>

## Recap

- The address in `bind` decides who gets through: 127.0.0.1 for the Pi itself, 0.0.0.0 for everybody who reaches it. It is compared with the address that was dialled.
- "Refused" from the laptop, and success on the Pi: look at the bind address.
- Make the text of an error before the call, above all if a function has to work for it.

So you have the choice between "nobody but the Pi" and "everybody". What you really want is a third thing: only those who may log in to the Pi.
