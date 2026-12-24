# Accept a visitor: one listener, many conversations

**Where we are.** In lesson 1 the kernel took calls for your program and lined them up in a queue. Nobody ever answered them. The missing call is `accept()`. It introduces the one idea that confuses almost everybody at first: a server uses *two kinds* of socket.

## The receptionist and the consultants

Think of the front desk of an office. The receptionist greets each visitor and hands them to a consultant. The visitor and the consultant then talk in a room of their own. The receptionist does not take part. They are already looking at the door again.

The listening socket is the receptionist. Every call to `accept()` produces a new socket, the consultant, for exactly one visitor.

```text
              fd 3  listening on 127.0.0.1:5050
             /   |   \
        accept accept accept
           /     |     \
       fd 4     fd 5     fd 6
         |        |        |
     client    client    client
     :49058    :49070    :49074
```

You close a conversation socket when that conversation is over. You close the listening socket when the shop shuts for good.

> **Key term — accept:** takes the oldest finished connection from the queue and returns a new descriptor for it. If the queue is empty, it waits.

All of these sockets use port 5050 on our side. How does the kernel know which packet belongs to which descriptor? From the four numbers you met in module 06: address and port on one side, address and port on the other. The client's port is different each time, so no two conversations look the same.

## What accept needs, and what it returns

`accept()` can also tell you who called. You offer it an empty address struct, and it fills that in:

| Argument | Going in | Coming out |
|---|---|---|
| listening descriptor | which door | unchanged |
| pointer to an address | empty space | the visitor's address and port |
| pointer to a length | how much space you offer | how much was used |

The length is used in both directions. You must set it before *every* call. If it still holds 0, the kernel believes you offered no space and writes no address.

Setting it only once, before the loop, is a mistake that hides. After an IPv4 visitor it holds 16, and 16 is enough for the next IPv4 visitor, so nothing goes wrong. It shows when an IPv6 visitor follows: that address needs 28 bytes, and you get the first 16.

We use the Linux version, `accept4()`. It takes one more argument for flags, and we always pass `SOCK_CLOEXEC`. With this flag, a program that your server starts later does not inherit the conversation. Without it, a forgotten copy in the other program would keep the connection open after you closed yours. The flag is not passed on from the listening socket, so you have to ask for it here again.

### When accept fails

| errno | What happened | What to do |
|---|---|---|
| `EINTR` | a signal, a small notice from the system to your program, interrupted the wait | call again |
| `ECONNABORTED` | the visitor gave up while standing in the queue | call again |
| `EMFILE` | your program has too many descriptors open | real trouble: report it |
| anything else | the listener itself has a problem, or it is not a listener at all | report it |

The first two say nothing about the server's health. A server that stops because one visitor walked away can be switched off by anybody. Signals get their own lesson in module 14. For now, retry on `EINTR`, as `recv_some()` already does.

### The loop

A server that never ends has this shape:

```text
   +--> accept one client      (waits here if nobody calls)
   |    talk to it
   |    close its descriptor
   +--------+
```

> **Key term — iterative server:** a server that finishes with one client before it accepts the next. It is the simplest correct server, and the one you build in this module.

## See it in C++

`demos/visitor_book.cpp` greets three visitors and then stops, so that you can see the whole life of a server in one screen of output.

```cpp
// Greets three visitors, one after the other, and shows which descriptor does what.
//   visitor_book [port]
#include <netinet/in.h>
#include <sys/socket.h>

#include <cstdint>
#include <iostream>
#include <string>

#include "nk/address.hpp"
#include "nk/error.hpp"
#include "nk/tcp.hpp"
#include "nk/unique_fd.hpp"

int main(int argc, char** argv) {
  try {
    const int port = argc > 1 ? std::stoi(argv[1]) : 5050;

    const nk::UniqueFd listener(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
    if (!listener) nk::throw_errno("socket");
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(static_cast<std::uint16_t>(port));
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (::bind(listener.get(), reinterpret_cast<const sockaddr*>(&address), sizeof address) < 0) {
      nk::throw_errno("bind");
    }
    if (::listen(listener.get(), 64) < 0) nk::throw_errno("listen");
    std::cout << "listener is descriptor " << listener.get() << ", port " << port << std::endl;

    for (int visitor = 1; visitor <= 3; ++visitor) {
      nk::SocketAddress peer;
      peer.length = sizeof peer.storage;   // in: the space we offer. out: the space used
      const nk::UniqueFd client(::accept4(listener.get(),
                                          reinterpret_cast<sockaddr*>(&peer.storage),
                                          &peer.length, SOCK_CLOEXEC));
      if (!client) nk::throw_errno("accept");

      std::cout << "visitor " << visitor << " is descriptor " << client.get() << ", calling from "
                << peer.to_string() << std::endl;
      nk::send_all(client.get(), nk::as_bytes("You are visitor " + std::to_string(visitor) +
                                              ", calling from " + peer.to_string() + "\n"));
    }   // end of the loop body: client's destructor closes the conversation, not the listener
  } catch (const std::exception& problem) {
    std::cerr << "visitor_book: " << problem.what() << "\n";
    return 1;
  }
}
```

The lines that matter:

- `nk::SocketAddress peer;` is the struct from module 07. It has room for any address family. `peer.length` is set to all the space there is, right before the call and inside the loop, so it is fresh every time.
- `const nk::UniqueFd client(::accept4(...))` puts the new descriptor into an owner on the same line. From here on, no early `return` and no exception can leak it.
- `peer.to_string()` gives text such as `127.0.0.1:49058`.
- `nk::send_all` does not care who called whom. Once a connection exists, both ends are equal: everything you know about `send`, `recv` and end-of-file from module 07 applies unchanged.
- The closing brace of the loop does real work. `client` is destroyed there, and the conversation ends. `listener` was made outside the loop and lives on.

> **Common mistake:** Talking on the listening socket. `recv` on it fails with "Transport endpoint is not connected", and `send` with "Broken pipe". The listener has no other end. If a server shows such a message for every visitor, look for the wrong descriptor first.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m08/visitor_book
listener is descriptor 3, port 5050
```

It waits inside `accept4()`. It uses no processor time while it does: the kernel wakes it when somebody calls. In a second SSH window, visit three times. `-N` tells `nc` to hang up when its input ends, and `</dev/null` gives it an input that ends at once:

```text
$ nc -N 127.0.0.1 5050 </dev/null
You are visitor 1, calling from 127.0.0.1:49058
$ nc -N 127.0.0.1 5050 </dev/null
You are visitor 2, calling from 127.0.0.1:49070
$ nc -N 127.0.0.1 5050 </dev/null
You are visitor 3, calling from 127.0.0.1:49074
```

Lines two to four of the first window are new:

```text
listener is descriptor 3, port 5050
visitor 1 is descriptor 4, calling from 127.0.0.1:49058
visitor 2 is descriptor 4, calling from 127.0.0.1:49070
visitor 3 is descriptor 4, calling from 127.0.0.1:49074
```

Look at the descriptor numbers. The listener stays 3. Every visitor is 4, because the previous visitor's descriptor was closed before the next one arrived and the kernel reuses the lowest free number. The diagram above showed 4, 5 and 6. That is what you would see if three conversations were open at the same time.

This also explains why closing a descriptor twice is dangerous, as you learned in module 02. The second close could hit the next visitor's 4.

The visitors' ports are different each time. Those are ephemeral ports, chosen by the kernel for `nc`.

The program has ended. If you start it again within a minute, it stops with `bind: Address already in use`. You did nothing wrong. Until lesson 4 explains it, take another port for each new run, as in `./build/m08/visitor_book 5056`.

> **On the bench:** Watch the calls themselves: `strace -e trace=accept4,close ./build/m08/visitor_book 5057`. After each visit you see `close(4)`, and then the next `accept4(3, ` hangs, unfinished, until somebody calls. The finished lines contain `[128 => 16]`. That is the length going in and coming out: 128 bytes offered, 16 used by an IPv4 address.

## Check yourself

1. Three clients are connected to one server at the same moment. How many sockets does the server program hold?
<details><summary>Answer</summary>Four: one listening socket and one for each conversation.</details>

2. You move `client` out of the loop into a `std::vector<nk::UniqueFd>` and never remove anything. What happens after some days?
<details><summary>Answer</summary>No conversation is ever closed. The clients wait for an end that does not come, and one day <code>accept4()</code> fails with <code>EMFILE</code>, because the program has used up its descriptors.</details>

3. The visitor's address is `192.168.1.23:51514`. May you connect to that port to call them back?
<details><summary>Answer</summary>No. 51514 is the ephemeral port of this one conversation. Nothing listens there. Answer on the descriptor that you got from <code>accept4()</code>.</details>

## Recap

- `accept4()` returns a new descriptor for one conversation. The listening descriptor stays as it is.
- Set the address length before every call, and retry on `EINTR` and `ECONNABORTED`.
- An iterative server loops: accept, talk, close.

So far only programs on the Pi could call. The next lesson opens the door to your laptop, and looks carefully at who else then comes in.
