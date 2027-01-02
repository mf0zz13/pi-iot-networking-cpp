# Marks of your own

**Where we are.** In module 07 you saw that one `recv` is not one message, and you learned a rule: never treat what one `recv` brings as one message. In module 08 your LED server kept that rule, because the lab gave you a finished `read_line`. We never looked inside. And in the walkthrough there was a server without line endings, whose client got `OK red onOK red=on yellow=off` and couldn't tell where a reply ended. In this module you solve that properly. First you see why the quick repairs are none.

## Before you start

Log in to the Pi, fetch what has changed, and build this module:

```text
pi@sentinel:~ $ git -C ~/course pull
pi@sentinel:~ $ cd ~/course/code
pi@sentinel:~/course/code $ cmake -S m09-framing -B build/m09
pi@sentinel:~/course/code $ cmake --build build/m09 -j2
```

All commands of the lessons run in `~/course/code`. Sometimes you need a second SSH window. We call the two A and B. In each new one, type `cd ~/course/code` first. The breadboard stays as it is. You need it in the tutorial and in the lab.

## A tape without marks

TCP is the paper tape from module 07. The bytes come out of the slot in the order in which they were typed, and none is missing in between. If the line breaks, the tape ends early (module 07, lesson 7). But nothing on it shows where the writer paused.

> **Key term — message boundary:** the place in a stream of bytes where one message ends and the next begins. TCP doesn't transmit it. If your program needs it, your program has to put it into the bytes.

The sender knows the boundaries. The receiver needs them. Everything in this module is about getting them across.

There are three places on the way where pieces are joined or cut, and none of them asks you:

```text
 sender                               device
 send_all("red on")    -+
 send_all("green off") -+-> kernel ~~> kernel --> recv_some
 send_all("yellow on") -+    |          |           |
                           joins and  collects   takes what
                           cuts as    while you  is there
                           it likes   are busy
```

## See it in C++

What does that do to a device? `demos/glued_messages.cpp` plays both ends of a connection. The device in it makes the classic mistake: it takes each receive for one command. There are four scenes, and the mistake is in all of them:

```cpp
// A device that takes each receive for one command. When does that work, and when not?
#include <exception>
#include <iostream>
#include <string>
#include <vector>

#include "nk/bytes.hpp"
#include "nk/tcp.hpp"
#include "nk/tcp_server.hpp"

struct Scene {
  std::string title;
  std::vector<std::string> parts;   // one send_all for each
  bool looks_after_each_send;       // false: the device is busy until everything is sent
  std::size_t room;                 // the size of its receive buffer
};

bool is_command(const std::string& text) {
  return text == "red on" || text == "green off" || text == "yellow on";
}

void play(const Scene& scene) {
  // Both ends of the conversation live in this one program.
  const nk::UniqueFd listener = nk::tcp_listen(0);
  nk::UniqueFd sender = nk::tcp_connect("127.0.0.1", nk::local_port(listener.get()));
  const nk::Accepted device = nk::tcp_accept(listener.get());

  nk::Bytes buffer(scene.room);
  int obeyed = 0;
  const auto receive_once = [&] {
    const std::size_t count = nk::recv_some(device.fd.get(), buffer);
    if (count == 0) return false;
    const std::string piece = nk::to_text(nk::ByteView(buffer).first(count));
    if (is_command(piece)) ++obeyed;   // the mistake: a piece is not a message
    std::cout << " [" << piece << "]";
    return true;
  };

  std::cout << scene.title << "\n ";
  for (const std::string& part : scene.parts) {
    nk::send_all(sender.get(), nk::as_bytes(part));
    if (scene.looks_after_each_send) receive_once();
  }
  sender.reset();   // hang up, so that the next loop ends
  while (receive_once()) {
  }
  std::cout << "\n  obeyed: " << obeyed << " of 3\n";
}

int main() {
  try {
    const std::vector<std::string> commands{"red on", "green off", "yellow on"};
    play({"1. the device looks after every send", commands, true, 64});
    play({"2. it is busy, and looks later", commands, false, 64});
    play({"3. busy, and room for only 10 bytes", commands, false, 10});
    play({"4. never busy, but one command comes in two parts",
          {"red", " on", "green off", "yellow on"}, true, 64});
  } catch (const std::exception& problem) {
    std::cerr << "glued_messages: " << problem.what() << "\n";
    return 1;
  }
}
```

- One program can play both ends, because the kernel completes the connection before anybody calls `tcp_accept` (module 08, lesson 3).
- `looks_after_each_send` is the only difference between scene 1 and scene 2. It stands for a device that is quick, and for one that is reading its sensor at that moment.
- `receive_once` is the mistake: one `recv_some`, one comparison.
- `sender.reset()` hangs up. Then `recv_some` returns 0, and the last loop ends.

## Run it

Three commands are sent each time. **Write down first how many are obeyed in each scene.**

```text
pi@sentinel:~/course/code $ ./build/m09/glued_messages
1. the device looks after every send
  [red on] [green off] [yellow on]
  obeyed: 3 of 3
2. it is busy, and looks later
  [red ongreen offyellow on]
  obeyed: 0 of 3
3. busy, and room for only 10 bytes
  [red ongree] [n offyello] [w on]
  obeyed: 0 of 3
4. never busy, but one command comes in two parts
  [red] [ on] [green off] [yellow on]
  obeyed: 2 of 3
```

Scene 1 is your desk, with a quick program and nothing else to do. Everything works. This is where many people stop testing.

Scenes 2 and 3 are the same sender. All 24 bytes arrive, in the right order, and the device obeys nothing. In scene 3 there are even three receives for three commands. The number is right, and every piece is wrong.

In scene 4 the device is quick, and one command is lost all the same, because it came in two parts.

## Repairs that repair nothing

Three ideas come to everybody. Hold each of them against the four scenes:

| Idea | Helps in | Fails in |
|---|---|---|
| Sleep a little between the sends | scene 2, if the device is busy for a shorter time than you sleep | scene 2 with a longer wait, scene 4 |
| Make the receive buffer larger | none: scene 3 becomes a second scene 2 | scenes 2, 3 and 4 |
| Wait for the answer before you send the next command | scenes 2 and 3 | scene 4 |

The third idea is a good one, and many protocols work that way. If the next command isn't sent before the answer is there, two commands are never on the way together. But one command can still arrive in parts. And it needs a partner who answers everything. Our device will send temperatures every two seconds without being asked, and it shouldn't have to wait for permission.

> **Common mistake:** Trying one of these on a quiet desk, seeing it work, and moving on. The mistake is still there. It waits for a slower network, a busier Pi, or a longer message.

## Four ways to mark an end

Putting boundaries into a stream is called **framing**, and one marked message is a **frame**. (In module 06 a frame was the envelope on the cable. It is the same idea, several layers further down.) There are four common ways:

| Way | How the receiver finds the end | Weak spot |
|---|---|---|
| fixed size | each message has exactly N bytes | short ones waste room, long ones don't fit |
| hang up | the stream ends (module 07, lesson 7) | one message for each connection |
| end mark | a special byte, such as a newline | that byte may not occur in the message |
| length in front | a number says how many bytes follow | the number can lie |

You will build the last two. Lessons 2 to 4 are about the end mark, and lessons 5 to 11 about the length. Then two programs can exchange messages, and lessons 12 and 13 settle who may say what.

> **Pi 4B limit:** A Pi that reads a sensor, switches LEDs and writes a file is scene 2 again and again. While your program does something else, bytes keep arriving and pile up in the kernel. On this device glued messages are the normal case, and not bad luck.

> **On the bench:** Watch the calls themselves: `strace -e trace=sendto,recvfrom ./build/m09/glued_messages`. (`send` and `recv` appear under these names.) Count the `sendto` lines and the `recvfrom` lines of scene 2.

## Check yourself

1. Client and server run on the same Pi. The client sends `red on` with one `send_all`. May it arrive in two pieces?

<details><summary>Answer</summary>Yes. With six bytes it will hardly ever happen, but TCP doesn't promise that it won't. A correct receiver copes with it.</details>

2. You make the receive buffer 64 KiB, so that every message fits. Which scenes still fail?

<details><summary>Answer</summary>Scenes 2, 3 and 4. In scene 3 the pieces aren't cut any more, but now all 24 bytes come with one receive, as in scene 2, and it is still 0 of 3. In scene 4 one message still arrives in parts. <code>recv_some</code> returns what is there. It doesn't wait until the buffer is full.</details>

3. Why is scene 1 dangerous, although it obeys all three commands?

<details><summary>Answer</summary>It has the same mistake as the others, and it hides it. The test is green because of the timing, and the timing changes when the device moves out of your room.</details>

## Recap

- TCP keeps the bytes and their order. The boundaries between messages are your job.
- Sleeping and larger buffers repair nothing. Waiting for answers helps against glued messages, and not against cut ones.
- Framing puts the boundaries into the bytes, as an end mark or as a length in front.

An end mark is quickly sent. The work is on the other side, because the pieces have to be put together again. For that you need a table.
