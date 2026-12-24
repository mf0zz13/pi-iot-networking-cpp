# One object per client: nk::Connection

**Where we are.** Lessons 1 to 5 gave you four parts: a socket that never waits, a loop with handlers, an object that is kept alive by a share, and an output buffer. Each worked in a demo of its own. A server needs all four for every client. This lesson fits them together into `nk::Connection`. There is no new system call in it. What is new is the *order* in which things happen.

## A guest with a room key

A hotel does not follow its guests around. A guest checks in and gets a key. While the key is out, the room is theirs. Checking out has a fixed order: take the bags out of the room, tell the front desk, hand back the key. Hand back the key first, and the next guest may stand in the room while your bags are still in it.

A descriptor number is such a key. The kernel gives it to the next visitor as soon as you close it.

## Checking in: create()

```cpp
nk::Connection::create(loop, std::move(fd),
    [](nk::Connection& c, nk::ByteView data) { c.send(data); },   // on_data
    [](nk::Connection& c) { /* it has ended */ },                 // on_close
    64 * 1024);                                                   // max_buffered
```

That is a complete echo client handler, without the hole of lesson 2. `create()` does three things:

1. It makes the socket non-blocking (lesson 1).
2. It builds the object, held by a `shared_ptr` (lesson 4).
3. It registers a handler that has captured this `shared_ptr` by value (lessons 3 and 4). From now on the loop is an owner.

Two C++ details help you to read the header:

- `create()` is **static**: it belongs to the class and is called without an object, as `Connection::create(...)`. The constructor is private, so `create()` is the only way in. There can never be a `Connection` without a `shared_ptr`, and `shared_from_this()` always works.
- **A lambda has the same access as the function it is written in.** `create()` is a member of the class, so a lambda inside it may call private functions and use private data of any `Connection`. The handler in the loop calls the private `handle(events)` that way.

`handle()` then looks at the event bits. For input it does **one read of at most 16 KiB per turn**, and passes the bytes to `on_data`. It does not read until `EAGAIN`. The loop is level-triggered, so the rest is reported again, and the other clients get their turn in between.

## In the middle: send(), in numbers

`OutBox` in lesson 5 put everything into its buffer first and offered the buffer to the kernel afterwards. That is simple, and it copies every byte. `send()` offers new data to the kernel **directly**, but only if nothing is waiting. Whatever the kernel leaves over is copied into the buffer.

Here is one connection with `max_buffered` = 100:

| What happens | Kernel takes | Waiting after it | Watching for |
|---|---|---|---|
| `send(60 bytes)` | 60 | 0 | input |
| `send(80 bytes)` | 30 | 50 | input, room |
| `send(50 bytes)` | not asked | 100 | input, room |
| the loop reports room | 70 | 30 | input, room |
| `send(90 bytes)` | not asked | would be 120 | too much: fails |

Look at the third line. Exactly 100 bytes are allowed. And in the last line the kernel may well have room, but older bytes go first, so nobody asks it.

## Checking out: close(), step by step

`close()` does few things, and their order is most of the work. Read the last column twice:

| Step | Why here, and not later or earlier |
|---|---|
| 1. If the state is Closed, return. Otherwise set it to Closed. | `on_close` may call `close()` again. It must find the door shut, or the two call each other for ever. |
| 2. Take a share: `shared_from_this()`. | The next step destroys the handler in the loop, and with it perhaps the last share of this object. |
| 3. Remove the descriptor from the loop. | Remove first, then close: lesson 3. |
| 4. Empty the output buffer. | Nobody will send it now. |
| 5. Call `on_close`. | The owner looks the client up in a map *by its number*. So `fd()` must still be valid. |
| 6. Close the descriptor. | From here on the number may belong to somebody else. |

When the function returns, the share from step 2 goes. If it was the last one, the object is destroyed now, with nobody inside.

## The four states

```text
 Open     -- close_after_flush() -------------> Flushing
 Open     -- client has finished sending -----> Flushing
 Open     -- send(): client gone or too slow -> Failed
 Open     -- close() -------------------------> Closed

 Flushing -- buffer empty, or client gone ----> Closed
 Failed   -- next turn of the loop -----------> Closed
```

| State | Reads? | Writes? | `open()` |
|---|---|---|---|
| Open | yes | yes | true |
| Flushing | no | only what is waiting | false |
| Failed | no | no | false |
| Closed | no | no | false |

**Flushing** exists because of goodbyes. After `bye`, a plain `close()` would throw away what is still in the buffer. `close_after_flush()` sends it first. If nothing is waiting, it closes at once.

**Failed** exists because of a trap that you can work out by now. Picture a message to everybody:

```cpp
for (auto& [fd, client] : clients) client->send(news);
```

Client 3 is too slow, and its limit is reached. If `send()` closed the connection right there, `on_close` would run, and `on_close` erases client 3 from `clients`: from the map that the loop is walking over at this moment. That is the sawn-off branch from lesson 4 again, with a map in place of an object.

So `send()` never calls `on_close`. It marks the connection as Failed, throws away what is waiting, and calls `shutdown()` on the socket. The socket is then "hung up", epoll reports `EPOLLHUP`, and in its *next turn* the loop closes the connection. By then the walk over the map is over. This is a pattern worth remembering: **do not tear down what others may be using; make a note, and let the loop do it.**

> **Common mistake:** Capturing the connection's own `shared_ptr` in `on_data`. That is the circle from lesson 4. Use the parameter `c`.

## See it in C++

`demos/life_of_a_client.cpp` plays three scenes with the finished class. You will write the important parts of this class yourself in the lab. Here you see what it must do.

```cpp
// Three short scenes with the finished nk::Connection: who owns it, how it says goodbye,
// and what happens to a client that is too slow while we walk over a list of clients.
#include <sys/socket.h>

#include <chrono>
#include <cstdint>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <utility>

#include "nk/bytes.hpp"
#include "nk/connection.hpp"
#include "nk/error.hpp"
#include "nk/event_loop.hpp"
#include "nk/tcp.hpp"
#include "nk/unique_fd.hpp"

using namespace std::chrono_literals;

struct Line {
  nk::UniqueFd ours, theirs;   // our end goes into the loop, theirs plays the client
};

Line open_line() {
  int ends[2];
  if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, ends) < 0) nk::throw_errno("socketpair");
  return {nk::UniqueFd(ends[0]), nk::UniqueFd(ends[1])};
}

std::string hear(const Line& line) {
  nk::Bytes buffer(400'000);
  const std::size_t got = nk::recv_some(line.theirs.get(), buffer);
  return got < 100 ? nk::to_text(nk::ByteView(buffer).first(got)) : std::to_string(got) + " bytes";
}

const char* yes_no(bool value) { return value ? "yes" : "no"; }

void tell_end(nk::Connection& c) {
  std::cout << "  on_close: fd still valid: " << yes_no(c.fd() >= 0) << ", open: " << yes_no(c.open()) << "\n";
}

void scene_1_the_loop_owns_it() {
  std::cout << "-- 1: nobody but the loop holds the connection\n";
  nk::EventLoop loop;
  Line line = open_line();
  const auto on_data = [](nk::Connection& c, nk::ByteView data) {
    if (nk::to_text(data) == "quit") return c.close();
    c.send(data);
  };
  // We keep no shared_ptr, only a weak_ptr that looks and does not own.
  const std::weak_ptr<nk::Connection> watcher =
      nk::Connection::create(loop, std::move(line.ours), on_data, tell_end);
  std::cout << "after create: alive: " << yes_no(!watcher.expired()) << "\n";
  nk::send_all(line.theirs.get(), nk::as_bytes("hello"));
  loop.run_once(0ms);
  std::cout << "client hears: " << hear(line) << "\n";
  nk::send_all(line.theirs.get(), nk::as_bytes("quit"));
  loop.run_once(0ms);
  std::cout << "after quit: alive: " << yes_no(!watcher.expired()) << "\n";
}

void scene_2_a_goodbye_that_takes_time() {
  std::cout << "-- 2: close_after_flush with a full buffer\n";
  nk::EventLoop loop;
  Line line = open_line();
  const auto c = nk::Connection::create(loop, std::move(line.ours), nullptr, tell_end);
  c->send(nk::Bytes(300'000));
  c->close_after_flush();
  std::cout << "open: " << yes_no(c->open()) << ", still waiting: " << c->buffered() << "\n";
  std::cout << "client hears: " << hear(line) << "\n";
  loop.run_once(0ms);
  std::cout << "client hears: " << hear(line) << "\n";
}

void scene_3_too_slow() {
  std::cout << "-- 3: news for three clients, and one of them never reads\n";
  nk::EventLoop loop;
  Line lines[3] = {open_line(), open_line(), open_line()};
  std::map<int, std::shared_ptr<nk::Connection>> clients;
  for (Line& line : lines) {
    const auto c = nk::Connection::create(
        loop, std::move(line.ours), nullptr,
        [&clients](nk::Connection& gone) { clients.erase(gone.fd()); }, 1000);   // max_buffered
    clients[c->fd()] = c;
  }
  // Fill the first client's buffers to the brim: the kernel's, and 1000 bytes of ours.
  const auto slow = clients.begin()->second;
  while (slow->buffered() == 0) slow->send(nk::Bytes(1000));
  slow->send(nk::Bytes(1000 - slow->buffered()));
  std::cout << "slow client: waiting " << slow->buffered() << ", open: " << yes_no(slow->open()) << "\n";

  for (auto& [fd, client] : clients) client->send(nk::as_bytes("news\n"));
  std::cout << "after the walk: slow one open: " << yes_no(slow->open()) << ", in the map: " << clients.size() << "\n";
  loop.run_once(0ms);
  std::cout << "one turn later: in the map: " << clients.size() << "\n";
}

int main() {
  try {
    scene_1_the_loop_owns_it();
    scene_2_a_goodbye_that_takes_time();
    scene_3_too_slow();
  } catch (const std::exception& problem) {
    std::cerr << "life_of_a_client: " << problem.what() << "\n";
    return 1;
  }
}
```

- `Line` holds the two ends of a `socketpair()`. `ours` goes into the loop, and `theirs` plays the client.
- In scene 1 nobody keeps the `shared_ptr` that `create()` returns. `watcher` only looks.
- In scene 2, 300,000 bytes are too much for the kernel at once, so the goodbye has to wait.
- In scene 3 the limit is 1000 bytes. The first client is filled to exactly 1000. Then everybody gets five bytes more.

## Run it

```text
pi@sentinel:~/course/code $ cmake --build build/m13 -j2
pi@sentinel:~/course/code $ ./build/m13/life_of_a_client
-- 1: nobody but the loop holds the connection
after create: alive: yes
client hears: hello
  on_close: fd still valid: yes, open: no
after quit: alive: no
-- 2: close_after_flush with a full buffer
open: no, still waiting: 80736
client hears: 219264 bytes
  on_close: fd still valid: yes, open: no
client hears: 80736 bytes
-- 3: news for three clients, and one of them never reads
slow client: waiting 1000, open: yes
after the walk: slow one open: no, in the map: 3
one turn later: in the map: 2
```

The two byte counts in scene 2 may differ on your Pi. Now find each step in the output:

- **Scene 1.** After `create` the object is alive, although we hold no share. After `quit` it is gone. In between, `on_close` ran with a valid `fd()` and with `open()` already false: steps 1, 5 and 6 from the table.
- **Scene 2.** `open` is `no` at once, but `on_close` comes only when the last byte has been handed to the kernel. The client can still read those bytes afterwards.
- **Scene 3.** The walk ends safely with three clients in the map, one of them no longer open. One turn later there are two.

> **Pi 4B limit:** `max_buffered` is 1 MiB if you do not say otherwise. That is generous for a small board, so our servers set 64 KiB themselves. Do not rely on a default for something that can use up your memory.

> **On the bench:** Predict, then try. In scene 3, change `client->send(...)` in the walk to `client->close()`. On our PC the program ended with `Segmentation fault`: `on_close` erased the entry on which the walk was standing. AddressSanitizer says nothing here, because the step to the next map entry happens inside the ready-made C++ library, which is built without the checker. A tool helps you to find bugs. It does not prove that there are none.

## Check yourself

1. Someone swaps steps 5 and 6 of `close()`. The server erases clients with `clients.erase(c.fd())`. What goes wrong?

<details><summary>Answer</summary>After the descriptor is closed, <code>fd()</code> returns -1. The map has no entry -1, so nothing is erased. The map keeps its share, and the object is never destroyed.</details>

2. In scene 1, who holds a share of the connection while `on_data` runs?

<details><summary>Answer</summary>The handler in the loop. <code>quit</code> removes it from the loop, but <code>run_once()</code> holds on to the running handler until it returns, and <code>close()</code> takes a share of its own.</details>

3. Why does `send()` return without an error when the client is too slow?

<details><summary>Answer</summary>The caller may be in the middle of a list of clients. The connection notes the failure, <code>open()</code> becomes false, and <code>on_close</code> follows in the next turn of the loop.</details>

## Recap

- `create()` hands one share to the loop. That share is the connection's life insurance until `close()`.
- `close()` has a fixed order: state, share, loop, buffer, `on_close`, descriptor.
- `send()` never waits and never calls `on_close`. A client that is too slow is only marked, and the loop closes it.

In the tutorial you put the breadboard button and any number of network visitors into one loop, by hand. In the lab you finish the classes that make this comfortable.
