# One door, many conversations

**Where we are.** The kernel lets visitors in and has them wait on the bench (lesson 3). Now your program calls them to its desk, one by one. The call is `accept`, and it brings the one idea of this module that confuses nearly everybody at first: a server has **two kinds** of socket.

## The door and the desk

You open the office door and call "next, please". The first one on the bench gets up and sits down at your desk. Now you talk, at the *desk*. The door is still there, and it is still open. You don't talk to a door.

> **Key term — accept:** takes the first connection out of the queue, and returns a **new** descriptor for it. If the queue is empty, it waits.

```text
         fd 3   the door, listening on 127.0.0.1:5050
           |
           |  accept()     accept()     accept()
           v
         fd 4         fd 5         fd 6      a desk for each
           |            |            |
        visitor      visitor      visitor
        :45486       :45492       :45508
```

The listening socket stays as it is. For each visitor you get one more descriptor, and that one behaves exactly like the sockets from module 07: `send_all`, `recv_some`, the 0 at the end. Once the two are connected, nobody can tell any more who called whom.

All these conversations have port 5050 on our side. How does the kernel keep them apart? By the four numbers from module 06. The visitor's port is a different one each time.

## Who is calling?

`accept` can also tell you who it is. It wants an address and a length, and it treats the length as `getsockname` did in lesson 2:

| Argument | Goes in | Comes out |
|---|---|---|
| the listening descriptor | which door | unchanged |
| pointer to an address | empty room | the visitor's address and port |
| pointer to a length | how much room there is | how much is used |

So the length has to be set **before every call**. Set it once in front of the loop, and it works for a long time. After the first IPv4 visitor it says 16, and 16 is enough for the next one. Then an IPv6 visitor comes, needs 28 bytes, and gets the first 16.

We use the Linux version of the call, `accept4`. It has one more argument, for flags, and we pass `SOCK_CLOEXEC`. The door has this flag already, but the desk doesn't inherit it. Without the flag, a program that your server starts later gets a copy of the conversation. You close yours, and the visitor goes on waiting, because the copy is still open.

## See it in C++

`demos/visitor_book.cpp` greets three visitors and ends:

```cpp
// Greets three visitors, one after the other, and shows which descriptor does what.
//   visitor_book PORT          for example: visitor_book 5050
#include <sys/socket.h>

#include <exception>
#include <iostream>
#include <string>

#include "door.hpp"
#include "nk/address.hpp"
#include "nk/bytes.hpp"
#include "nk/tcp.hpp"

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: visitor_book PORT\n";
    return 2;
  }
  try {
    const nk::UniqueFd door = open_door("127.0.0.1", argv[1]);
    std::cout << "the door is descriptor " << door.get() << std::endl;

    for (int number = 1; number <= 3; ++number) {
      nk::SocketAddress peer;
      peer.length = sizeof peer.storage;   // before EVERY call: this much room there is
      const nk::UniqueFd visitor(::accept4(door.get(), reinterpret_cast<sockaddr*>(&peer.storage),
                                           &peer.length, SOCK_CLOEXEC));
      if (!visitor) nk::throw_errno("accept");

      const std::string who = "visitor " + std::to_string(number) + ", calling from " + peer.to_string();
      std::cout << who << ", descriptor " << visitor.get() << std::endl;
      nk::send_all(visitor.get(), nk::as_bytes("You are " + who + "\n"));
    }  // visitor closes its conversation here. The door stays open
  } catch (const std::exception& problem) {
    std::cerr << "visitor_book: " << problem.what() << "\n";
    return 1;
  }
}
```

- `peer` is made inside the loop, and its length is set right before the call. So it is fresh each time.
- `const nk::UniqueFd visitor(::accept4(...))` gives the new descriptor an owner at once.
- The closing brace of the loop does real work. `visitor` ends there, and that hangs up. `door` was made outside, and lives on.
- We talk to `visitor.get()`, never to `door.get()`.

## Run it

Window A:

```text
pi@sentinel:~/course/code $ ./build/m08/visitor_book 5050
the door is descriptor 3
```

It waits in `accept4`, and uses no processor time for that. Now visit it three times from window B. With `-d`, `nc` ends as soon as the server has hung up:

```text
$ nc -d 127.0.0.1 5050
You are visitor 1, calling from 127.0.0.1:45486
$ nc -d 127.0.0.1 5050
You are visitor 2, calling from 127.0.0.1:45492
$ nc -d 127.0.0.1 5050
You are visitor 3, calling from 127.0.0.1:45508
```

And in window A:

```text
visitor 1, calling from 127.0.0.1:45486, descriptor 4
visitor 2, calling from 127.0.0.1:45492, descriptor 4
visitor 3, calling from 127.0.0.1:45508, descriptor 4
```

The door is 3 the whole time. But every visitor is 4, and not 4, 5 and 6 as in the picture. The first conversation was closed before the second one began, so number 4 was free again. You would see 4, 5 and 6 if all three were there at the same time.

`strace` shows how door and desk take turns. This is the first visit:

```text
$ strace -e trace=accept4,close ./build/m08/visitor_book 5050
...
accept4(3, {sa_family=AF_INET, sin_port=htons(45520), sin_addr=inet_addr("127.0.0.1")}, [128 => 16], SOCK_CLOEXEC) = 4
visitor 1, calling from 127.0.0.1:45520, descriptor 4
close(4)                                = 0
accept4(3,
```

`[128 => 16]` is the length, going in and coming out. And the last line stands there unfinished: the program is waiting for the next one.

<!-- visual: door and desks. Fields: descriptor 3 (listening) stays; accept takes the first from the bench and gives a new descriptor; the closing brace frees it. Two choices: one after the other (always 4) and three at the same time (4, 5, 6). Show the visitors' ports as in the run. -->

> **Common mistake:** Talking to the door. `recv` on the listening socket reports "Transport endpoint is not connected", and `send` reports "Broken pipe". It has no other end. If your server shows one of these for *every* visitor, look for the wrong descriptor before you look at the network.

> **Pi 4B limit:** Each open conversation costs a descriptor, and a normal program may have about a thousand (module 02). A server that never closes its desks runs into that limit after some days. From then on `accept4` fails with "Too many open files", and nobody gets in, although the bench is full. `UniqueFd` in the loop makes that hard to do by accident.

> **On the bench:** Let two visitors come at the same moment, with `nc -d 127.0.0.1 5050 & nc -d 127.0.0.1 5050`. Both are served. Who waited where, and which descriptors did they get?

## Check yourself

1. Three visitors are at their desks at the same time. How many sockets does the server program have?

<details><summary>Answer</summary>Four: the door, and one for each conversation.</details>

2. You move `visitor` out of the loop, into a `std::vector<nk::UniqueFd>`, and never take anything out. What do the visitors notice?

<details><summary>Answer</summary>The server never hangs up. They get their greeting and then wait for an end that doesn't come. After about a thousand visitors nobody gets in any more.</details>

3. The visitor's address is `192.168.1.23:51514`. Can your server call back there tomorrow?

<details><summary>Answer</summary>No. 51514 is an ephemeral port (lesson 2). It belonged to this one conversation, and nobody listens there.</details>

## Recap

- `accept4` returns a new descriptor for one conversation. The listening socket stays as it is.
- Set the length of the address before every call, and ask for `SOCK_CLOEXEC` again.
- The closing brace of the loop hangs up on the visitor, and not on the door.

Up to now every visitor came from 127.0.0.1, the Pi itself. Your laptop is still outside.
