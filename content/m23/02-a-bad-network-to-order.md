# A bad network, to order

**Where we are.** You have a ranked list of faults from lesson 1. But how do you make a line silent for exactly 20 seconds, 50 times in a row? Pulling a cable is good for one evening. In module 17 you built `mqtt_tap`, a program that sat between a client and the broker and passed every byte on. This lesson turns that idea into a tool that passes them on *badly*. In the lab you write it.

## The sorting office with a wicked manager

Letters go from your town to the next through a sorting office. Normally you never think about it. Now a wicked manager takes over. Letters lie around for a day, a parcel is split into twenty small ones, one morning the whole building is locked. The people at both ends haven't changed. They only see that the post has become strange.

> **Key term — proxy:** a program that accepts a connection in place of the real server, opens a second connection to it, and moves the bytes from one to the other.

The device needs no change. You give it another port in its settings, and that is all:

```text
 sentinel                chaos_proxy              mosquitto
          connection A                connection B
 port=8884 ----------> 8884      ----------------> 8883
           <----------           <----------------
```

There are **two** TCP connections, and that explains a lot. Each has its own handshake, its own end and its own reset. The kernel confirms the bytes of connection A as soon as the proxy's machine has them, whether or not B is moving. So our "stall" is not the same as a cut cable: TCP is happy, and only the application gets no answer. That makes it the harder test for your program. For the other kind, pull the cable.

TLS does not mind the proxy. It checks the certificate against the *name* in the settings, and that is still `localhost`. The proxy sees only encrypted bytes, and may do with them what it likes.

## Every piece gets a time to leave

How do you delay bytes without sleeping? One sleep would stop everybody. The answer is a waiting room. When bytes arrive, you write a time on them, "may leave at 12:00:00.200", and put them in a queue. A timer rings when the first one is due.

| Order | What it does with a piece |
|---|---|
| `delay 200` | time to leave = arrival + 200 ms |
| `chop 1` | cut it into pieces of 1 byte, each 1 ms after the one before |
| `corrupt 1000` | flip a bit in every 1000th byte before it goes into the queue |
| `stall` | the timer rings, but nobody opens the door |
| `cut` | empty the queue, reset both connections |
| `refuse` | no queue at all: the listening socket is closed |

Now there is a trap. You order `delay 300`, two pieces arrive, then you order `delay 50`, and a third arrives. The third is due first. May it leave first?

Never. TCP is a stream. Bytes arrive in order or not at all, and no program at the other end is prepared for anything else. A proxy that swaps pieces does not simulate a bad network. It simulates an impossible one, and you would hunt bugs that cannot happen.

## See it in C++

`demos/waiting_room.cpp` tries two designs with these three pieces.

```cpp
// Three pieces of text arrive, and each must leave later. In between, the delay gets shorter.
// Two designs: every piece has a timer of its own, or all stand in one queue with one timer.
#include <sys/epoll.h>

#include <algorithm>
#include <chrono>
#include <deque>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include "nk/event_loop.hpp"
#include "nk/timer.hpp"

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using Ms = std::chrono::milliseconds;

struct Arrival {
  std::string text;
  Ms delay;          // the setting at the moment when it arrives
};
const std::vector<Arrival> kArrivals{{"first", 300ms}, {"second", 300ms}, {"third", 50ms}};

long since(Clock::time_point start) {
  return std::chrono::duration_cast<Ms>(Clock::now() - start).count();
}

void own_timers() {
  nk::EventLoop loop;
  std::vector<std::unique_ptr<nk::TimerFd>> timers;
  const auto start = Clock::now();
  for (const Arrival& piece : kArrivals) {
    timers.push_back(std::make_unique<nk::TimerFd>());
    nk::TimerFd& timer = *timers.back();
    timer.arm(piece.delay);
    loop.add(timer.fd(), EPOLLIN, [&timer, &piece, start](std::uint32_t) {
      timer.acknowledge();
      std::cout << "  " << since(start) << " ms: " << piece.text << "\n";
    });
  }
  while (since(start) < 400) loop.run_once(50ms);
}

void one_queue() {
  struct Waiting {
    Clock::time_point leaves;
    std::string text;
  };
  nk::EventLoop loop;
  nk::TimerFd timer;
  std::deque<Waiting> queue;
  const auto start = Clock::now();
  for (const Arrival& piece : kArrivals) queue.push_back({Clock::now() + piece.delay, piece.text});

  const auto deliver = [&] {
    // Only the front may leave. If it is not due yet, the others wait behind it.
    while (!queue.empty() && queue.front().leaves <= Clock::now()) {
      std::cout << "  " << since(start) << " ms: " << queue.front().text << "\n";
      queue.pop_front();
    }
    if (queue.empty()) return loop.stop();
    const auto left = std::chrono::ceil<Ms>(queue.front().leaves - Clock::now());
    timer.arm(std::max(left, 0ms));
  };
  loop.add(timer.fd(), EPOLLIN, [&](std::uint32_t) {
    timer.acknowledge();
    deliver();
  });
  timer.arm(0ms);
  loop.run();
}

int main() {
  std::cout << "a timer for every piece:\n";
  own_timers();
  std::cout << "one queue, one timer:\n";
  one_queue();
}
```

- `own_timers` is the design that comes to mind first. Each piece has a `TimerFd`, and each does the right thing by itself.
- `one_queue` looks only at the front. `deliver` sends everything at the front that is due, then arms the one timer for the next piece. If the front is not due, whatever stands behind it waits.
- `std::chrono::ceil` rounds up to whole milliseconds. Rounding down could ring a moment too early, find nothing due, and ring again at once, many times (module 14).

## Run it

```text
$ ./build/m23/waiting_room
a timer for every piece:
  50 ms: third
  300 ms: first
  300 ms: second
one queue, one timer:
  300 ms: first
  300 ms: second
  300 ms: third
```

The queue is right, and it is also cheaper. Chop one kilobyte into single bytes, and the first design opens a thousand timers. The process would run out of descriptors.

## Three more facts for the lab

**Small pieces need a switch.** The kernel does not like tiny packets. If you send one byte and then another, it may hold back the second one until the first is confirmed, and then send all it has together. This is **Nagle's algorithm**, and it saves a lot of traffic. It also puts our chopped bytes together again. The option `TCP_NODELAY` switches it off:

```cpp
const int on = 1;
::setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);
```

Even then, the receiver may get several pieces with one `recv`, if it was slow. The proxy can make small pieces likely, but it cannot forbid that they meet again.

**The end is a kind of data.** A device sends its last reading and closes the connection. With `delay 200`, the reading waits in the proxy for 200 ms, but the end is noticed now. If you pass the end on at once, the last reading is lost, and it is the proxy's fault. So the end stands in the queue as well, behind everything that was said before.

**Nobody deletes from inside.** You know this trap from module 22, lesson 4. The handler of a connection is running, and somebody destroys that connection. The proxy follows a simple rule. Handlers only *put things into queues* and arm the timer. All sending and all deleting happens in one function that the timer calls.

> **Common mistake:** Putting no limit on the queue. During a stall the client goes on sending, and the proxy keeps everything. After a night there is no memory left, and the kernel ends a program of its choice, perhaps the device you are testing. Our limit is 1 MiB per direction. Above that, the visitor is cut off.

> **Pi 4B limit:** Proxy, device and broker can all run on the one Pi. The memory is no problem, and four cores are plenty. But they share the card, the power and the processor's heat. What you measure this way is right for the *logic*, and too friendly for the timing: between two programs on one board, a packet needs far less than a millisecond. `delay 40` in both directions is closer to a broker on the internet.

## What it cannot do

Our proxy works on bytes, not on packets. It cannot lose one packet or send one twice. It doesn't have to: TCP repairs that before your program notices, and what remains visible is a delay. For UDP it would matter. Linux can do such things inside the kernel, with a command called `tc` and its module `netem`. Look it up when you need it.

> **On the bench:** You have a wonderful proxy already, and it has a plug. Switch your home router off and on again. Watch the LEDs and take the time: from the first yellow to green. It is the most realistic test in this module, and it takes three minutes. Tell the others in the house first.

## Check yourself

1. Why must the proxy not use one thread with `sleep` for the delay?

<details><summary>Answer</summary>While it sleeps, it neither reads nor accepts nor listens to orders, and every other visitor waits as well. With one queue per direction and a timer, all of them wait side by side.</details>

2. The device connects through the proxy with TLS. Can you use <code>corrupt</code> to change 21.5 into 31.5 at the broker?

<details><summary>Answer</summary>No. TLS checks every record, and one flipped bit makes the check fail. The receiver ends the connection. You will see that in the lab.</details>

3. With <code>delay 200</code>, a client sends "bye" and closes. After how long may the server see the end?

<details><summary>Answer</summary>After "bye" has arrived, so after about 200 ms. The end waits behind the data.</details>

## Recap

- A proxy holds two TCP connections, and the device only needs another port in its settings.
- One queue per direction, a time to leave on every piece, one timer. The order never changes.
- The end of a connection waits its turn too, and only the timer's function sends and deletes.

Faults that you order show the weak points of an hour. Some illnesses need a day. Next, you learn how to look for those.
