# One call, one message: UDP sockets

**Where we are.** In module 09 you built a whole decoder because TCP forgets where one message ends and the next begins. And your hub still has to be told the Pi's address by hand. This module looks at the other transport from module 06, UDP. It keeps messages apart by itself, and it can reach machines whose address you do not know. In return it takes away things that you have come to rely on.

## Postcards instead of a phone call

A TCP connection is a phone call. You dial, someone picks up, and you talk until one of you hangs up.

UDP is a stack of postcards. You write an address on each one and drop it into the box. Every postcard is complete in itself. Nobody has to agree to receive it, and nobody tells you whether it arrived. A single letter box takes postcards from everyone.

> **Key term — datagram:** one UDP message with its address information. It is delivered whole or not at all. Two datagrams are never glued together, and one is never delivered in halves.

## Fewer calls than TCP

| Step | TCP server | UDP receiver |
|---|---|---|
| make the socket | `socket(…, SOCK_STREAM, …)` | `socket(…, SOCK_DGRAM, …)` |
| claim a port | `bind` | `bind` |
| get ready for clients | `listen` | – |
| take one client | `accept`, a new descriptor each | – |
| receive | `recv` | `recvfrom`: data **and** sender |
| "the peer has left" | `recv` returns 0 | does not exist |

The sender is even simpler. It makes a socket and calls `sendto` with the destination. It needs no `connect`, because there is nothing to agree on first. If the socket has no port yet, the kernel gives it a free one at the first send, and answers come back to that port.

```text
 sender                         receiver (bound to a port)
 sendto("red on",    to) --->  [red on   ]  recvfrom
 sendto("green off", to) --->  [green off]  recvfrom
 sendto("yellow on", to) --->  [yellow on]  recvfrom
                                  ^
                     the kernel keeps them apart
```

`sendto` and `recvfrom` are `send` and `recv` with two extra arguments, an address and its length. You have used the same pair with `accept4` in module 08. In `recvfrom`, the length goes in as "this much space" and comes out as "this much used".

## See it in C++

You don't have to take the table on trust. This program sends the same three messages through TCP and through UDP and prints what each receive returns. It plays both roles, so there is no second window to manage.

```cpp
// The same three messages through TCP and through UDP. What does each receive return?
#include <sys/socket.h>

#include <array>
#include <chrono>
#include <iostream>
#include <string>
#include <thread>

#include "nk/address.hpp"
#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/tcp.hpp"
#include "nk/tcp_server.hpp"
#include "nk/unique_fd.hpp"

const std::array<const char*, 3> messages{"red on", "green off", "yellow on"};

void show(const char* what, nk::ByteView data) {
  std::cout << what << data.size() << " bytes: [" << nk::to_text(data) << "]\n";
}

void through_tcp() {
  const nk::UniqueFd listener = nk::tcp_listen(0);
  const nk::UniqueFd sender = nk::tcp_connect("127.0.0.1", nk::local_port(listener.get()));
  const nk::Accepted receiver = nk::tcp_accept(listener.get());
  for (const char* message : messages) nk::send_all(sender.get(), nk::as_bytes(message));
  std::this_thread::sleep_for(std::chrono::milliseconds(100));

  std::array<std::uint8_t, 64> buffer{};
  const std::size_t n = nk::recv_some(receiver.fd.get(), buffer);
  show("TCP: ", nk::ByteView(buffer).first(n));
}

// Takes one datagram and prints it. Returns the address of its sender.
nk::SocketAddress receive_one(int fd, std::span<std::uint8_t> buffer) {
  nk::SocketAddress from;
  from.length = sizeof from.storage;   // in: the space we have. out: the size of the address
  const ssize_t n = ::recvfrom(fd, buffer.data(), buffer.size(), 0,
                               reinterpret_cast<sockaddr*>(&from.storage), &from.length);
  if (n < 0) nk::throw_errno("recvfrom");
  show("UDP: ", buffer.first(static_cast<std::size_t>(n)));
  return from;
}

void through_udp() {
  // The receiver has a fixed address. No listen(), no accept().
  const nk::UniqueFd receiver(::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0));
  if (!receiver) nk::throw_errno("socket");
  const nk::SocketAddress any_port = nk::resolve("127.0.0.1", 0, SOCK_DGRAM).front();
  if (::bind(receiver.get(), any_port.data(), any_port.length) < 0) nk::throw_errno("bind");
  const nk::SocketAddress to =
      nk::resolve("127.0.0.1", nk::local_port(receiver.get()), SOCK_DGRAM).front();

  // The sender needs no address of its own, and no connect().
  const nk::UniqueFd sender(::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0));
  if (!sender) nk::throw_errno("socket");
  // The text is ready before the call. Made after a failure, it could change errno.
  const std::string what = "send to " + to.to_string();
  const auto send = [&](nk::ByteView data) {
    if (::sendto(sender.get(), data.data(), data.size(), 0, to.data(), to.length) < 0) {
      nk::throw_errno(what);
    }
  };
  for (const char* message : messages) send(nk::as_bytes(message));
  send(nk::as_bytes(""));   // a datagram without content is legal

  std::array<std::uint8_t, 64> buffer{};
  receive_one(receiver.get(), std::span(buffer).first(5));   // too small on purpose
  receive_one(receiver.get(), buffer);
  receive_one(receiver.get(), buffer);
  const nk::SocketAddress from = receive_one(receiver.get(), buffer);
  std::cout << "the last one came from " << from.to_string() << ", the sender's port is "
            << nk::local_port(sender.get()) << "\n";
}

int main() {
  try {
    through_tcp();
    through_udp();
  } catch (const std::exception& problem) {
    std::cerr << "three_messages: " << problem.what() << "\n";
    return 1;
  }
}
```

The lines that matter:

- `through_tcp` is the experiment from module 09 in short form. It is here for comparison.
- `SOCK_DGRAM` chooses UDP. `resolve` takes the same constant, so that it looks for UDP addresses.
- `bind` with port 0 asks for any free port, and `local_port` from module 08 tells us which. It works for every kind of socket.
- After `bind`, the receiver is finished. No `listen`, no `accept`.
- There is no loop around `sendto`. In module 07 you needed `send_all`, because TCP may take only a part. A datagram goes out whole, or the call fails.
- `receive_one` gets the sender's address with every datagram. That is the only way to know whom to answer, because there is no connection to answer on.
- The first receive gets room for 5 bytes only. Watch what happens to the rest.

## Run it

```text
pi@sentinel:~/course/code $ cmake -S m10-udp-discovery -B build/m10
pi@sentinel:~/course/code $ cmake --build build/m10 -j2
pi@sentinel:~/course/code $ ./build/m10/three_messages
TCP: 24 bytes: [red ongreen offyellow on]
UDP: 5 bytes: [red o]
UDP: 9 bytes: [green off]
UDP: 9 bytes: [yellow on]
UDP: 0 bytes: []
the last one came from 127.0.0.1:50920, the sender's port is 50920
```

Four things to see:

1. TCP returned 24 glued bytes from one receive. UDP needed one receive per message, and each returned exactly one message.
2. `red on` has 6 bytes and we had room for 5. The `n` did not wait for the next call. It is **gone**. With TCP, the next `recv` would have returned it.
3. The fourth datagram is empty, and `recvfrom` returned 0. That is a message without content. It does **not** mean "the other side has hung up", because nobody was connected.
4. The sender never called `bind`, and still has a port. The kernel chose it at the first `sendto`.

> **Common mistake:** Copying the TCP loop with `if (n == 0) return;`. A UDP server written like that can be switched off by anybody who sends one empty datagram.

What about framing? For UDP you need no length prefix for the message as a whole: the datagram *is* the frame. You still need the rest of module 09. Magic, version, limits and careful parsing matter more here than before, since any program on the network may drop anything into your box.

## One box, two owners

One TCP habit has to stay behind. In module 08 you set `SO_REUSEADDR` on every listener, because a TIME_WAIT note could otherwise block the port for a minute. UDP has no connections, so it leaves no such notes. A UDP port is free as soon as its socket is closed, and there is nothing for the option to solve.

On Linux it even does harm. For TCP, a port that somebody listens on is refused with or without the option. For UDP, two sockets that **both** set it can bind the same port. Who gets the post then? `demos/same_port.cpp` binds two sockets to one port, sends ten datagrams there and counts:

```text
pi@sentinel:~/course/code $ ./build/m10/same_port
without SO_REUSEADDR
  bind: Address already in use
with SO_REUSEADDR
  the second bind works, too
  10 datagrams sent. first: 0, second: 10
```

The socket that was bound last gets all of them. The first one gets nothing, and no call tells it so. It waits as if nobody had written. Two separate programs behave the same way. This is the rule for a datagram to one machine's own address, as here. Groups and broadcast, in lesson 5, follow another one.

Suppose an old copy of your program still runs in a forgotten session, and you start a new one. Without the option, the second start fails at once and names the reason. With it, both run, and one of them is deaf. So for UDP we leave `SO_REUSEADDR` out. A port that is taken should be an error.

## Postcards from your laptop

`nc -u` speaks UDP. Let the Pi listen, and send from the laptop:

```text
pi@sentinel:~ $ nc -u -l 9000
```

```text
laptop$ printf 'red on' | nc -u -q0 sentinel.local 9000
```

`red on` appears on the Pi. Now stop the listener on the Pi with Ctrl-C and send again. The laptop shows no error: the send succeeded, and that says nothing about a listener. In module 07 the same test with TCP gave `Connection refused`. (macOS has no `-q0`; use `-w1`. On Windows, use a second SSH session on the Pi and the address 127.0.0.1.)

UDP can report `Connection refused` too, but you cannot count on it. A UDP socket may also call `connect`. That sends nothing. It only notes one address as the partner, so that `send` and `recv` work without an address. If the partner's machine answers "nobody listens on this port", a **later** call on that socket fails with `Connection refused`. `nc` does call `connect`, but with `-q0` it ends right after the send, so there is no later call. The sending socket in `three_messages` has no partner, and such a socket is not told at all. Besides, a firewall may swallow the answer.

> **On the bench:** Start `strace -f -e trace=sendto,recvfrom,bind,listen,accept4 ./build/m10/three_messages`. The TCP half needs `bind`, `listen` and `accept4`. The UDP half has one `bind`, and then every `recvfrom` line shows the sender's address.

> **Pi 4B limit:** Each TCP client costs your Pi a descriptor, buffers in the kernel and, so far, the full attention of your program. A UDP socket serves any number of senders with one descriptor. For short questions from many devices, that is a good fit for a small board.

## Check yourself

1. A client sends two datagrams of 100 bytes. The server calls `recvfrom` once, with room for 4096 bytes. How many bytes does it get?

<details><summary>Answer</summary>100. One call returns one datagram, however much room there is. The second one waits for the next call.</details>

2. Your protocol has messages of up to 300 bytes. How big should the receive buffer be?

<details><summary>Answer</summary>At least 300, or the end of a long message is thrown away. A little more is useful: if 301 bytes arrive, you can see that the message is too long and refuse it.</details>

3. Why does a UDP server need `recvfrom` where a TCP server uses `recv`?

<details><summary>Answer</summary>A TCP descriptor belongs to one client, so an answer has only one place to go. A UDP socket hears everybody. The server learns the sender of each datagram from <code>recvfrom</code>.</details>

## Recap

- One `sendto` is one datagram, and one `recvfrom` returns one datagram, never more.
- What does not fit into the receive buffer is lost. 0 bytes is a legal message.
- There is no connection, so there is no hang-up and no TIME_WAIT. A successful `sendto` does not prove that anybody listens.
- Leave `SO_REUSEADDR` out, so that a port that is taken is an error.

A datagram is whole or not at all. That raises the question of how big "whole" may be, and it is the next lesson.
