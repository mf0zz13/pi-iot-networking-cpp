# Output that waits its turn

**Where we are.** In lesson 1 `send()` took 73,088 of 150,000 bytes, and we left the rest lying there. `epoll_echo` in lesson 2 simply lost what did not fit. `send_all()` from module 07 would wait for room, and in an event loop waiting is forbidden. So we need a place to put the rest, and somebody who remembers it.

## The kitchen hatch

A restaurant kitchen has a hatch. The cook puts plates into it, and the waiter collects them. If the waiter is slow, the hatch fills up. The cook does not stand there holding a plate. It goes on the shelf behind, and as soon as there is room in the hatch, the plates move up, in the order in which they were cooked.

```text
 your code          your program          kernel
 send(data) ---> [ output buffer ] ---> [ socket buffer ] --> network
                   grows if the           fixed size;
                   client is slow         EPOLLOUT = there is room
```

> **Key term — output buffer:** bytes that our program has accepted for sending and the kernel has not taken yet.

The rules:

1. **Nothing is waiting:** offer the data to the kernel at once. Nearly always it takes everything, and we are done.
2. **Something is left over:** put it at the end of the buffer, and ask epoll for `EPOLLOUT`.
3. **Something is already waiting:** go to the end of the buffer, even if the kernel has room now. Otherwise a new message overtakes an old one, and TCP will deliver that mess in perfect order.
4. **`EPOLLOUT` arrives:** offer the front of the buffer, and remove what was taken.
5. **The buffer is empty:** stop asking for `EPOLLOUT`.

Rule 5 is the one that people forget. A socket has room for output almost all the time. Ask for `EPOLLOUT` when you have nothing to send, and the answer is "yes, there is room", at once, for ever.

## See it in C++

`demos/slow_reader.cpp` sends a million bytes to a reader who takes them in small helpings:

```cpp
// A sender that never waits, in front of a reader that takes its time.
#include <sys/epoll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iostream>

#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

class OutBox {
 public:
  OutBox(int epoll, int fd) : epoll_(epoll), fd_(fd) {
    epoll_event wanted{};   // events = 0: watch it, but for nothing at the moment
    if (::epoll_ctl(epoll_, EPOLL_CTL_ADD, fd_, &wanted) < 0) nk::throw_errno("epoll_ctl add");
  }

  void send(nk::ByteView data) {
    waiting_.insert(waiting_.end(), data.begin(), data.end());   // to the back of the queue
    flush();
  }

  // Offers the front of the queue to the kernel and keeps what it does not take.
  void flush() {
    if (!waiting_.empty()) {
      const ssize_t taken = ::send(fd_, waiting_.data(), waiting_.size(), MSG_NOSIGNAL);
      if (taken < 0 && errno != EAGAIN) nk::throw_errno("send");
      if (taken > 0) waiting_.erase(waiting_.begin(), waiting_.begin() + taken);
    }
    // Ask "tell me when there is room" only while something is waiting.
    std::uint32_t interest = 0;
    if (!waiting_.empty()) interest = EPOLLOUT;
    ask(interest);
  }

  void ask(std::uint32_t events) {
    epoll_event wanted{};
    wanted.events = events;
    if (::epoll_ctl(epoll_, EPOLL_CTL_MOD, fd_, &wanted) < 0) nk::throw_errno("epoll_ctl mod");
  }

  std::size_t waiting() const { return waiting_.size(); }

 private:
  int epoll_;
  int fd_;
  nk::Bytes waiting_;
};

// How often does epoll wake us within 50 ms, although we have nothing to send?
int count_wakeups(int epoll) {
  const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(50);
  int wakeups = 0;
  epoll_event ready;
  while (std::chrono::steady_clock::now() < end) {
    if (::epoll_wait(epoll, &ready, 1, 50) > 0) ++wakeups;
  }
  return wakeups;
}

int main() {
  try {
    int ends[2];
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0, ends) < 0) {
      nk::throw_errno("socketpair");
    }
    const nk::UniqueFd ours(ends[0]), reader(ends[1]);
    const nk::UniqueFd epoll(::epoll_create1(EPOLL_CLOEXEC));
    if (!epoll) nk::throw_errno("epoll_create1");

    OutBox box(epoll.get(), ours.get());
    box.send(nk::Bytes(1'000'000));
    std::cout << "send() came back at once, " << box.waiting() << " bytes are still waiting\n";

    nk::Bytes buffer(200'000);
    std::size_t received = 0;
    for (int turn = 1; box.waiting() > 0; ++turn) {
      // The slow reader takes a little ...
      const ssize_t got = ::read(reader.get(), buffer.data(), buffer.size());
      if (got > 0) received += static_cast<std::size_t>(got);
      // ... and as soon as the kernel has room, epoll tells the sender.
      epoll_event ready;
      if (::epoll_wait(epoll.get(), &ready, 1, 0) > 0) box.flush();
      std::cout << "turn " << turn << ": reader has " << received << ", waiting " << box.waiting() << "\n";
    }

    std::cout << "idle, interest 0:        " << count_wakeups(epoll.get()) << " wakeups in 50 ms\n";
    box.ask(EPOLLOUT);
    std::cout << "idle, EPOLLOUT left on:  " << count_wakeups(epoll.get()) << " wakeups in 50 ms\n";
  } catch (const std::exception& problem) {
    std::cerr << "slow_reader: " << problem.what() << "\n";
    return 1;
  }
}
```

- `send()` always puts the data at the back and then flushes from the front. That is rule 3 in its simplest form.
- `flush()` erases exactly what was taken: `waiting_.begin() + taken`. The rest stays, in order.
- `ask()` uses `EPOLL_CTL_MOD`. The descriptor stays on the list, and only what we wait for changes. Interest 0 is allowed.
- `count_wakeups()` measures what happens if you break rule 5.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m13/slow_reader
send() came back at once, 780736 bytes are still waiting
turn 1: reader has 200000, waiting 598016
turn 2: reader has 400000, waiting 415296
turn 3: reader has 584704, waiting 196032
turn 4: reader has 784704, waiting 13312
turn 5: reader has 984704, waiting 0
idle, interest 0:        0 wakeups in 50 ms
idle, EPOLLOUT left on:  150467 wakeups in 50 ms
```

This run is from a PC. Your Pi will show other numbers and the same picture.

The first line is the point of the lesson. The program handed over a million bytes and was free again immediately. The remaining 780,736 bytes flow out turn by turn, whenever the reader makes room. In between, the loop could serve a hundred other clients.

The last line shows the forgotten rule 5: 150,000 pointless turns in a twentieth of a second. That is a full processor core doing nothing.

> **Pi 4B limit:** On a Pi you *feel* this bug. One busy core warms the chip, and near 80 °C it slows itself down. If your device gets warm while nothing happens, run `top`. A program at 100 % that should be waiting is nearly always an event that nobody switches off.

## When the client never catches up

A buffer moves the problem; it does not remove it. A client that reads 1 KB per second while you produce 10 KB per second falls behind for ever. The buffer grows until the Pi has no memory left. Then the kernel ends a program, perhaps yours, and *all* clients lose their connection because of one.

> **Key term — backpressure:** the signal from a slow receiver back to the sender: "not so fast".

What can a sender do when the pressure rises?

| Reaction | Fits when |
|---|---|
| stop producing until there is room | you copy a file; every byte counts |
| throw away old messages | only the newest reading matters |
| close the connection | the client can connect again, and others must not suffer |

`send_all()` chose the first one by itself: it stood still. `nk::Connection` takes the third. It has a limit, `max_buffered`, and a client that lets more than that pile up is disconnected.

How large should the limit be? Do the sum for your board. 100 clients with 1 MiB each are 100 MiB in the worst case. On a Pi with 1 GB that is a tenth of the memory, for people who are not listening. With 64 KiB each it is 6.4 MB. The lab uses 64 KiB. A line of text has about 20 bytes. On top of what the kernel stores, a client must miss more than 3,000 lines before it is dropped.

## Meet nk::Connection

Everything from this module comes together in one class: the non-blocking socket, the handler in the loop, the shared ownership and the output buffer.

```cpp
nk::Connection::create(loop, std::move(fd),
    [](nk::Connection& c, nk::ByteView data) { c.send(data); },   // on_data
    [](nk::Connection& c) { /* it has ended */ },                 // on_close
    64 * 1024);                                                   // max_buffered
```

That is a complete echo client handler, without the hole of lesson 2. `create()` is a `static` function and the constructor is private. This way there can never be a `Connection` that no `shared_ptr` owns, and `shared_from_this()` always works.

A connection is in one of four states:

```text
 Open     -- close_after_flush() -------------> Flushing
 Open     -- client hung up ------------------> Flushing
 Open     -- send(): client gone or too slow -> Failed
 Open     -- close() -------------------------> Closed

 Flushing -- buffer empty --------------------> Closed
 Failed   -- next turn of the loop -----------> Closed
```

| State | Reads? | Writes? | `open()` |
|---|---|---|---|
| Open | yes | yes | true |
| Flushing | no | only what is waiting | false |
| Failed | no | no | false |
| Closed | no | no | false |

**Flushing** exists because of goodbyes. After `bye`, a plain `close()` would throw away what is still in the buffer. `close_after_flush()` sends it first.

**Failed** exists because of a trap that you can work out by now. Picture a message to everybody:

```cpp
for (auto& [fd, client] : clients) client->send(news);
```

Client 3 is too slow, and its limit is reached. If `send()` closed the connection right there, `on_close` would run, and `on_close` erases client 3 from `clients`: from the map that the loop is walking over at this moment. That is the sawn-off branch from lesson 4 again, with a map in place of an object.

So `send()` never calls `on_close`. It marks the connection as Failed and calls `shutdown()` on the socket. The socket is then "hung up", epoll reports `EPOLLHUP`, and in its *next turn* the loop closes the connection. By then the walk over the map is over. This is a pattern worth remembering: **do not tear down what others may be using; make a note, and let the loop do it.**

> **Common mistake:** Capturing the connection's own `shared_ptr` in `on_data`. That is the circle from lesson 4. Use the parameter `c`.

> **On the bench:** Run `top` in a second window and start `slow_reader` a few times. Then change the program so that it counts wakeups for 20 seconds with `EPOLLOUT` left on, and watch `vcgencmd measure_temp`.

## Check yourself

1. The buffer holds "AAA". The socket has room again, but `EPOLLOUT` has not been handled yet. Your code calls `send("BBB")`. Why must "BBB" not go to the kernel directly?

<details><summary>Answer</summary>The client would receive "BBBAAA". Older bytes always go first, so "BBB" joins the end of the buffer.</details>

2. `flush()` offers 1000 bytes, and `send()` returns 400. What is in the buffer afterwards, and what do you ask epoll for?

<details><summary>Answer</summary>The last 600 bytes. Keep asking for <code>EPOLLOUT</code>, because something is still waiting.</details>

3. Why does `Connection::send()` return without an error when the client is too slow?

<details><summary>Answer</summary>The caller may be in the middle of a list of clients. The connection notes the failure, <code>open()</code> becomes false, and <code>on_close</code> follows in the next turn of the loop.</details>

## Recap

- What the kernel does not take now goes into an output buffer, in order, and leaves on `EPOLLOUT`.
- Ask for `EPOLLOUT` only while something is waiting, or the loop spins.
- Every buffer needs a limit. netkit closes the connection, and it does so from the loop, never from inside `send()`.

You have all the parts. In the tutorial you put the breadboard button and any number of network visitors into one loop, by hand. In the lab you finish the classes that make this comfortable.
