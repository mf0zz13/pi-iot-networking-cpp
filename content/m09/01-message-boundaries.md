# TCP does not know where your message ends

**Where we are.** In module 07 you saw in four experiments that a receive returns whatever is there: two commands at once, or half of one. In module 08 your LED server worked anyway, because the lab gave you `read_line`. This lesson opens that black box, shows what it costs, and looks for something better.

## The marks you have to make yourself

Module 07 compared TCP with a paper tape that comes out of a slot in the wall. The tape is complete and in order. It has no marks where one `send_all` ended and the next one began.

> **Key term — message boundary:** the point in a byte stream where one message ends and the next begins. TCP does not transmit boundaries. If your program needs them, your program must put them into the bytes.

The sender knows the boundaries. The receiver needs them. Everything in this module is about getting them across.

```text
 sender                               receiver
 send_all("red on")   -+
 send_all("green off") +> kernel ~~~> kernel --> recv_some
 send_all("yellow on")-+  buffer      buffer     (your size)
                             |            |          |
                        may join     waits until  takes at
                        and cut      you read     most N
```

There are three places on the way where data is joined or cut, and none of them asks your program first.

## See it in C++

What does this do to a device? The program below plays both roles. It connects to itself and sends three commands with three calls. The receiving half makes the classic mistake: it takes every receive for one command.

```cpp
// What happens to a device that takes each receive for one command?
#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#include "nk/bytes.hpp"
#include "nk/tcp.hpp"
#include "nk/tcp_server.hpp"

bool is_command(const std::string& text) {
  return text == "red on" || text == "green off" || text == "yellow on";
}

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
  std::this_thread::sleep_for(std::chrono::milliseconds(100));   // we are "busy"

  std::cout << "receive buffer of " << buffer_size << " bytes:\n";
  std::vector<std::uint8_t> buffer(buffer_size);
  int obeyed = 0;
  while (true) {
    const std::size_t n = nk::recv_some(receiver.fd.get(), buffer);
    if (n == 0) break;
    const std::string piece = nk::to_text(nk::ByteView(buffer).first(n));
    const bool known = is_command(piece);   // the mistake: a piece is not a message
    if (known) ++obeyed;
    std::cout << "  [" << piece << "] " << (known ? "obeyed" : "unknown command") << "\n";
  }
  std::cout << "  3 commands sent, " << obeyed << " obeyed\n";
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
- The short sleep stands for a device that is busy with something else. It also makes the output the same on every run.
- `nk::ByteView(buffer).first(n)` is the part of the buffer that is real this time. Never look past `n`.

## Run it

Build the module once. All of its demos end up in `build/m09`:

```text
pi@sentinel:~/course/code $ cmake -S m09-framing -B build/m09
pi@sentinel:~/course/code $ cmake --build build/m09 -j2
pi@sentinel:~/course/code $ ./build/m09/glued_messages
receive buffer of 64 bytes:
  [red ongreen offyellow on] unknown command
  3 commands sent, 0 obeyed
receive buffer of 10 bytes:
  [red ongree] unknown command
  [n offyello] unknown command
  [w on] unknown command
  3 commands sent, 0 obeyed
```

All 24 bytes arrived, complete and in order, and the device obeyed nothing. In the second half there are three receives for three commands. The number is right, and every piece is wrong.

## Repairs that do not repair

Three quick fixes come to mind. Look at each one closely.

| Idea | What it helps | What it leaves broken |
|---|---|---|
| Sleep between the sends | glued messages become rarer on your desk | a receiver that is busy for longer than the sleep; cut messages |
| A bigger receive buffer | fewer cuts at the end of the buffer | glued messages; messages that arrive in parts |
| Wait for the answer before sending the next message | two messages are never on the way together, so nothing is glued | a message can still arrive in parts |

The third one is a real improvement, and many protocols work like that. But it needs a peer that answers everything. Our device should send temperatures every two seconds without being asked, and it should not have to wait for permission.

> **Common mistake:** Testing one of these on a quiet desk, seeing it work, and moving on. The fault depends on network speed, load and luck. It comes back in the field.

> **Pi 4B limit:** A Pi 4B that also reads a sensor and switches LEDs is sometimes busy for a few milliseconds, or much longer if a program blocks. Network data keeps arriving meanwhile and piles up in the kernel. So glued messages are normal on this device, not rare.

## What read_line did, and its price

`read_line` from the lab of module 08 is a real repair. It reads up to a newline, and the newline is a mark in the stream. Look at how it reads: one byte per `recv_some`. It can never take too much, so it never has to keep anything for later.

The price is one system call per byte. For `led red on` and its newline, that is 11 trips into the kernel. For a command now and then, nobody will notice. For a device that sends and receives all day it is waste, and the trick only works for text.

A better reader takes everything that is there with one call, and sorts it out afterwards. It then sometimes holds half a message, and needs a place to keep it.

## Four ways to mark the end

Marking boundaries in a stream is called **framing**. One marked message is a **frame**. (Module 06 used the same word for a unit on the Ethernet cable. The idea is the same, several layers further down.) There are four common ways.

| Way | How the receiver finds the end | Good for | Weak spot |
|---|---|---|---|
| Fixed size | every message has N bytes | one kind of small record | wastes space, cannot grow |
| Close the connection | the stream ends | one single answer | needs a new connection per message |
| Delimiter | a special byte, such as a newline | text that people type and read | the special byte may not occur inside a message |
| Length prefix | a number in front says how many bytes follow | binary data, any content | unreadable without tools; the number can lie |

In this module you build the last two. Both work with the same idea: collect bytes until a whole message is there, then hand it out.

Why not choose fixed size for our device? Its telemetry has a metric name, and names have different lengths. We would have to reserve room for the longest name anybody will ever use, and send that room every time.

> **On the bench:** Count the system calls yourself: `strace -e trace=recvfrom ./build/m09/glued_messages`. Linux uses `recvfrom` underneath `recv`. The first run needs two calls, one for all the data and one for the 0 at the end. `read_line` would need 24 calls for the same bytes.

## Check yourself

1. Client and server run on the same Pi, and the client sends `"red on"` with one `send_all`. May the server receive it in two pieces?

<details><summary>Answer</summary>Yes. It will rarely happen for six bytes, but TCP does not promise otherwise. A correct receiver handles it.</details>

2. You make the receive buffer 64 KiB so that every message fits. Which problem remains?

<details><summary>Answer</summary>Two of them. Several messages can still arrive glued together, and a message can still arrive in parts, because <code>recv_some</code> returns what is there and does not wait until the buffer is full.</details>

3. A client always waits for an answer before it sends its next command. Which fault can the server no longer see, and which one remains?

<details><summary>Answer</summary>Two commands can no longer arrive glued together, because the second is not sent until the first has been answered. One command can still arrive in several pieces.</details>

## Recap

- TCP keeps bytes complete and in order. It does not keep message boundaries.
- Sleeping, bigger buffers and waiting for answers do not repair that. Reading one byte per system call does, at a price.
- Framing puts the boundaries into the bytes. The usual ways are a delimiter and a length prefix.

The next lesson takes the delimiter way, and builds the shape of decoder that you will use for the rest of the course.
