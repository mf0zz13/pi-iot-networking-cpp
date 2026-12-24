# TCP does not know where your message ends

**Where we are.** In module 07 you learned that TCP delivers a stream of bytes, and in module 08 you built a server that turns bytes from a client into LED changes. One question was left open: when bytes arrive, how does the server know where one command stops and the next one starts?

## A conveyor belt, not a mailbox

It is tempting to think of `send_all` as posting a letter. One call, one letter, and the other side opens one letter per `recv_some`.

TCP does not work like that. Think of a conveyor belt between two rooms. You put three things on the belt. Someone in the other room lifts off whatever fits in both hands. They may take all three at once, or one and a half.

The belt keeps its promise. Everything arrives, in order, undamaged. But it carries no marks that say "this was one call of `send_all`". Nobody promised you those marks.

Here the picture has done its job. The precise statement is this:

> **Key term — message boundary:** the point in a byte stream where one message ends and the next begins. TCP does not transmit boundaries. If your program needs them, your program must put them into the bytes.

## Why the pieces come out differently

Between the two programs sit several buffers. Each one is allowed to join or cut the data.

```text
 sender                               receiver
 send_all("red on")   -+
 send_all("green off") +> kernel ~~~> kernel --> recv_some
 send_all("yellow on")-+  buffer      buffer     (your size)
                             |            |          |
                        may join     waits until  takes at
                        and cut      you read     most N
```

Four things decide what one `recv_some` returns:

| Cause | Effect |
|---|---|
| The sender's kernel packs small sends together | several messages in one receive |
| A long message does not fit into one segment | one message in several receives |
| Your program was busy, and data piled up | several messages in one receive |
| Your buffer is smaller than what is waiting | a message cut in the middle |

None of these is an error. All of them change with network speed, load and luck. That is what makes this bug nasty: a program that ignores boundaries often works on your desk, where the network is fast and quiet, and fails in the field.

## See it in C++

This program plays both roles. It connects to itself, sends three commands with three calls, and prints what each receive returns. Then it does the same with a smaller receive buffer.

```cpp
// Three sends, but how many receives? TCP carries bytes, not messages.
#include <chrono>
#include <cstdint>
#include <iostream>
#include <thread>
#include <vector>

#include "nk/bytes.hpp"
#include "nk/tcp.hpp"
#include "nk/tcp_server.hpp"

void send_three_and_receive(std::size_t buffer_size) {
  // Both ends of the conversation live in this one program.
  const nk::UniqueFd listener = nk::tcp_listen(0);
  const std::uint16_t port = nk::local_port(listener.get());
  nk::UniqueFd sender = nk::tcp_connect("127.0.0.1", port);
  const nk::Accepted receiver = nk::tcp_accept(listener.get());

  for (const char* message : {"red on", "green off", "yellow on"}) {
    nk::send_all(sender.get(), nk::as_bytes(message));
  }
  sender.reset();   // close, so that the loop below ends
  std::this_thread::sleep_for(std::chrono::milliseconds(100));

  std::cout << "receive buffer of " << buffer_size << " bytes:\n";
  std::vector<std::uint8_t> buffer(buffer_size);
  while (true) {
    const std::size_t n = nk::recv_some(receiver.fd.get(), buffer);
    if (n == 0) break;
    const nk::ByteView piece = nk::ByteView(buffer).first(n);
    std::cout << "  got " << n << " bytes: [" << nk::to_text(piece) << "]\n";
  }
}

int main() {
  send_three_and_receive(64);
  send_three_and_receive(10);
}
```

The lines that matter:

- `nk::tcp_listen(0)` asks for any free port, and `local_port` tells us which one we got. Both are from module 08. The connection is complete as soon as the kernel has it in the backlog, so one program can call `tcp_connect` first and `tcp_accept` afterwards.
- The `for` loop calls `send_all` three times. Each call sends exactly one command.
- `sender.reset()` closes the sending side. The receiving loop then ends with 0, the end of the stream.
- The short sleep lets everything arrive before we look. It makes the output the same on every run. Real programs do not get this courtesy, and must work with any split.
- `nk::ByteView(buffer).first(n)` is the part of the buffer that is real this time. Never look past `n`.

## Run it

Build the module once. All of its demos end up in `build/m09`:

```text
pi@sentinel:~/course/code $ cmake -S m09-framing -B build/m09
pi@sentinel:~/course/code $ cmake --build build/m09 -j2
pi@sentinel:~/course/code $ ./build/m09/glued_messages
receive buffer of 64 bytes:
  got 24 bytes: [red ongreen offyellow on]
receive buffer of 10 bytes:
  got 10 bytes: [red ongree]
  got 10 bytes: [n offyello]
  got 4 bytes: [w on]
```

Three sends became one receive. With the small buffer they became three receives, which is the right number, and every one of them is wrong. Comparing `[red ongree]` with `"red on"` gives "unknown command", and the rest of `green off` turns up in the next piece.

> **Common mistake:** "Fixing" this with a sleep between the sends. It makes the glued case rarer on your desk. It does nothing about messages that are cut, and it fails as soon as the receiver is busy for longer than the sleep.

## Four ways to mark the end

Marking boundaries in a stream is called **framing**. One marked message is a **frame**. There are four common ways.

| Way | How the receiver finds the end | Good for | Weak spot |
|---|---|---|---|
| Fixed size | every message has N bytes | one kind of small record | wastes space, cannot grow |
| Close the connection | the stream ends | one single answer | needs a new connection per message |
| Delimiter | a special byte, such as a newline | text that people type and read | the special byte may not occur inside a message |
| Length prefix | a number in front says how many bytes follow | binary data, any content | unreadable without tools; the number can lie |

In this module you build the last two. Both work with the same idea: collect bytes until a whole message is there, then hand it out.

Why not choose fixed size for our device? Its telemetry has a metric name, and names have different lengths. We would have to reserve room for the longest name anybody will ever use, and send that room every time.

> **Pi 4B limit:** A Pi 4B that also reads a sensor and switches LEDs is sometimes busy for a few milliseconds, or much longer if a program blocks. Network data keeps arriving meanwhile and piles up in the kernel. So glued messages are normal on this device, not rare.

> **On the bench:** Run `strace -e trace=sendto,recvfrom ./build/m09/glued_messages`. Linux uses these two system calls underneath `send` and `recv`. You see three sends, and then receives that do not match them.

## Check yourself

1. Client and server run on the same Pi, and the client sends `"red on"` with one `send_all`. May the server receive it in two pieces?

<details><summary>Answer</summary>Yes. It will rarely happen for six bytes, but TCP does not promise otherwise. A correct receiver handles it.</details>

2. You make the receive buffer 64 KiB so that every message fits. Which problem remains?

<details><summary>Answer</summary>Two of them. Several messages can still arrive glued together, and a message can still arrive in parts, because <code>recv_some</code> returns what is there and does not wait until the buffer is full.</details>

3. Why can the receiver not use "whatever one call returned" as the message, even if the sender waits a second between messages?

<details><summary>Answer</summary>The receiver may itself be late by more than a second, and then finds two messages waiting. A network delay has the same effect.</details>

## Recap

- TCP keeps bytes complete and in order. It does not keep message boundaries.
- One receive can hold several messages, part of one, or both.
- Framing puts the boundaries into the bytes. The usual ways are a delimiter and a length prefix.

The next lesson takes the delimiter way, and builds the shape of decoder that you will use for the rest of the course.
