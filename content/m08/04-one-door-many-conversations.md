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

All these conversations have port 5050 on our side. How does the kernel keep them apart? By the four numbers from module 06, two addresses and two ports. At least one of the four is different. In the run below it is the visitor's port. Two laptops may well call from the same port, and then their addresses differ.

## Who is calling?

`accept` can also tell you who it is. As with `getsockname` in lesson 2, you pass pointers to an empty address and to a length. This one variable holds two different lengths, one after the other:

| | Who sets it | What it says |
|---|---|---|
| the length that goes in | you, before the call | how much room there is: 128 bytes |
| the length that comes back | the kernel, during the call | how long this visitor's address is: 16 bytes for IPv4, 28 for IPv6 |

After the call your 128 is gone. If you call again now, the number of the last visitor goes in, and the kernel takes it for the room that you offer. It never writes more than that, and it doesn't complain.

We let one variable serve two doors, one for IPv4 and one for IPv6. We set it to 128 in front of the first call, and then never again:

| Call | Goes in | Comes back | Visitor | What we read |
|---|---|---|---|---|
| 1 | 128 | 16 | `127.0.0.1` | `127.0.0.1` |
| 2 | 16 | 28 | `::1` | `::` |
| 3 | 28 | 28 | `::1` | `::1` |

In call 2 the address needed 28 bytes, and there was room for 16. The kernel wrote the first 16, and the end of the address is missing. The 28 that came back is the length of the whole address, and not of the part that was written. Call 3 is right again, but only because the visitor before it had a long address.

So set the length **before every call**. If you set it only once, a single IPv4 door won't show you the mistake, because every address there has 16 bytes.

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

The door is 3 the whole time. But every visitor is 4, and not 4, 5 and 6 as in the picture. The first conversation was closed before the second one began, so number 4 was free again, and the kernel always gives out the lowest free number (module 01). It is the same if all three sit on the bench already, because the server hangs up on one before it calls in the next. You would see 4, 5 and 6 only if the server let all three stay.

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

```visual
file: door-and-desks.html
caption: Three visitors are waiting. Which descriptors do they get if you hang up after each, and which if all three stay?
text: At the top is the kernel's queue with three visitors, known by their ports: :45486, :45492 and :45508. Below it are the descriptors of your program: 3 is the door, and 4, 5 and 6 are free. Fields show what accept4 returned last, how many sockets are in use, and on whom the program has hung up. You choose between two servers.
  Hang up after each, step 1: accept4 takes :45486 out of the queue and returns 4. Now two sockets are in use.
  Step 2: the closing brace hangs up, and 4 is free again.
  Steps 3 and 4: :45492 gets 4 as well, and leaves. Steps 5 and 6: the same with :45508. Three visitors, and each of them was 4.
  All three stay, step 1: :45486 gets 4. Step 2: 4 is taken, so :45492 gets 5. Step 3: :45508 gets 6. Now four sockets are in use, three conversations and the door.
  With both servers the door is 3 the whole time. The number only says which one was free, and not how many visitors there have been. The picture is a simulation with the ports of our run.
```

> **Common mistake:** Talking to the door. `recv` on the listening socket reports "Transport endpoint is not connected", and `send_all` reports "Broken pipe". It has no other end. If your server shows one of these for *every* visitor, look for the wrong descriptor before you look at the network. (A plain `send` without `MSG_NOSIGNAL` reports nothing here. The signal SIGPIPE ends your server, as in module 07, lesson 11.)

> **Pi 4B limit:** Each open conversation costs a descriptor, and the number of them is limited, often to 1024 (`ulimit -Sn`, module 02). A server that never closes its desks runs into that limit after some days. From then on `accept4` fails with "Too many open files", and nobody gets in, although the bench is full. `UniqueFd` in the loop makes that hard to do by accident.

> **On the bench:** The server under `strace` is still waiting for two more visitors. Let them come at the same moment, with `nc -d 127.0.0.1 5050 & nc -d 127.0.0.1 5050`. Both are served. Who waited where, and which descriptors did they get? After the third visitor the server ends by itself. If yours is still waiting, stop it with Ctrl-C.

## Check yourself

1. Three visitors are at their desks at the same time. How many sockets does the server program have?

<details><summary>Answer</summary>Four: the door, and one for each conversation.</details>

2. Let the loop run for ever, and not only three times. Then move `visitor` out of it, into a `std::vector<nk::UniqueFd>`, and never take anything out. What do the visitors notice?

<details><summary>Answer</summary>The server never hangs up. They get their greeting and then wait for an end that doesn't come. When the limit of open descriptors is reached, nobody gets in any more.</details>

3. The visitor's address is `192.168.1.23:51514`. Can your server call back there tomorrow?

<details><summary>Answer</summary>You can't count on it. The address names one end of a conversation that is over. A high number like this was probably picked by the visitor's kernel for this one call (lesson 2), and nothing says that anybody listens there. If your server is to call back, both sides must agree on a port at which the visitor listens.</details>

## Recap

- `accept4` returns a new descriptor for one conversation. The listening socket stays as it is.
- Set the length of the address before every call, and ask for `SOCK_CLOEXEC` again.
- The closing brace of the loop hangs up on the visitor, and not on the door.

Up to now every visitor came from 127.0.0.1, the Pi itself. Your laptop is still outside.
