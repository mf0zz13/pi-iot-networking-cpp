# Lost, doubled, overtaken

**Where we are.** Module 06 told you that UDP datagrams can disappear, and lesson 2 counted on it. In this lesson you lose data on your own Pi, first in earnest and then in a controlled way. Then you give the receiver a way to notice.

## Real loss, without any network

People imagine that data is lost in cables. Far more often it is lost in a queue. Think of a letter box with room for a few hundred postcards. If you are on holiday, the postman puts them in until the box is full. The rest he throws away, and he does not leave a note.

Every UDP socket has such a box, the **receive buffer**. This program stuffs 5000 datagrams into it before the receiver looks for the first time:

```cpp
// Real loss, inside one machine: a receiver that is busy while datagrams keep coming.
#include <sys/socket.h>

#include <cerrno>
#include <cstdint>
#include <iostream>

#include "nk/address.hpp"
#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/tcp_server.hpp"   // local_port
#include "nk/unique_fd.hpp"

int main() {
  try {
    const nk::UniqueFd receiver(::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0));
    if (!receiver) nk::throw_errno("socket");
    const nk::SocketAddress any_port = nk::resolve("127.0.0.1", 0, SOCK_DGRAM).front();
    if (::bind(receiver.get(), any_port.data(), any_port.length) < 0) nk::throw_errno("bind");
    const nk::SocketAddress to =
        nk::resolve("127.0.0.1", nk::local_port(receiver.get()), SOCK_DGRAM).front();

    const nk::UniqueFd sender(::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0));
    if (!sender) nk::throw_errno("socket");
    constexpr std::uint32_t count = 5000;
    int errors = 0;
    for (std::uint32_t number = 0; number < count; ++number) {
      const nk::Bytes data = nk::ByteWriter().u32(number).take();
      if (::sendto(sender.get(), data.data(), data.size(), 0, to.data(), to.length) < 0) ++errors;
    }
    std::cout << "sent " << count << " datagrams, " << errors << " errors\n";

    // Only now does the receiver find time to look.
    std::uint32_t arrived = 0;
    std::uint32_t last = 0;
    while (true) {
      std::uint8_t buffer[4];
      // MSG_DONTWAIT: this one call must not wait. "Nothing there" is then the error EAGAIN.
      const ssize_t n = ::recvfrom(receiver.get(), buffer, sizeof buffer, MSG_DONTWAIT, nullptr, nullptr);
      if (n < 0 && errno == EAGAIN) break;
      if (n < 0) nk::throw_errno("recvfrom");
      last = nk::ByteReader(nk::ByteView(buffer, static_cast<std::size_t>(n))).u32();
      ++arrived;
    }
    std::cout << "received " << arrived << ", the last one is number " << last << "\n";
  } catch (const std::exception& problem) {
    std::cerr << "overflow: " << problem.what() << "\n";
    return 1;
  }
}
```

One flag is new. `MSG_DONTWAIT` says: this one call may not wait. If nothing is there, `recvfrom` fails at once with `EAGAIN`. As in module 07, it means "nothing right now".

```text
pi@sentinel:~/course/code $ ./build/m10/overflow
sent 5000 datagrams, 0 errors
received 221, the last one is number 220
```

Your number can differ. The size of the box is counted in bytes, including the kernel's own bookkeeping for each datagram, and `cat /proc/sys/net/core/rmem_default` shows it. On the machine of this run it is 212992 bytes.

This is worse than it seems:

- **0 errors.** `sendto` succeeded 5000 times. For UDP, success means "it has left this program". Nothing more.
- **The newest data was lost.** Numbers 0 to 220 are here. If these were temperatures, the program would now work through old readings, and the current one would be gone.

The kernel does count these cases. `nstat -az UdpRcvbufErrors` shows how many datagrams found a full box since the Pi started. It said 4779 after this run, exactly 5000 − 221: every missing datagram was lost at the box.

```visual
file: full-box.html
caption: A full box keeps the old datagrams and turns the new ones away.
text: A dashed line separates what the sender can know from what really happened. The receive buffer is drawn as a box with 221 places, and it fills up while the receiver does not look. The numbers 0 to 220 find a place, 0 at the bottom and 220 at the top, as the last to fit. Now the box is full.
  The numbers 221 to 4999 are turned away. That is 4779 datagrams. The sender has called sendto 5000 times and seen 0 errors.
  The receiver looks for the first time only now. Number 0 comes out first, the oldest of all. At the end it has received 221, and the last one is number 220. The new ones do not push the old ones out: they are the ones that are lost.
```

> **Pi 4B limit:** A Pi that is busy with something else for a moment is a receiver that does not look into its box. A thermal slowdown, a slow write to the microSD card or a `sleep` in your loop is enough. The remedy is to read often, and to do slow work somewhere else.

## Three things that can go wrong

| Event | A typical cause | Seen by the receiver as |
|---|---|---|
| lost | full buffer, bad Wi-Fi, cable pulled | a gap |
| doubled | somebody sent it again; a fault in the network | the same message twice |
| overtaken | two packets took different paths | an older message after a newer one |

On your home network, all three are rare, and that makes them hard to test.

## A bad network in a box

So we build a bad network. `lossy_relay` stands between two programs. It receives each datagram and rolls dice: pass it on, drop it, send it twice, or hold it back until another one has overtaken it. The heart of it:

```cpp
  void decide(const Parcel& parcel) {
    const unsigned roll = dice_() % 100;   // 0 to 99
    if (roll < drop_) {
      std::cout << "dropped" << std::endl;
    } else if (roll < drop_ + twice_) {
      std::cout << "sent twice" << std::endl;
      send(parcel);
      send(parcel);
      release();
    } else if (roll < drop_ + twice_ + hold_ && !held_) {
      std::cout << "held back" << std::endl;
      held_ = parcel;
    } else {
      std::cout << "passed on" << std::endl;
      send(parcel);
      release();
    }
  }
```

`dice_` is a `std::mt19937`, a random number generator from the standard library. Started with the same number, the *seed*, it produces the same sequence. So a failure can be repeated, as long as the datagrams reach the relay in the same order. Without a seed, the relay takes one from `std::random_device`, which asks the system for a number that nobody can predict. The rest of `demos/lossy_relay.cpp` contains nothing new.

## Number every message

> **Key term — sequence number:** a counter that the sender puts into each message. The receiver compares it with the number it expects.

The receiver keeps two values:

- **expects**: the number that should come next. That is one more than the highest number so far, so it never goes down.
- **missing**: the numbers below it that have not come. They may be lost, or only late.

An example: 0 to 4 have arrived. The receiver expects 5, and nothing is missing. Then these arrive, one per line:

| Arrives | Conclusion | Then expects | Then missing |
|---|---|---|---|
| 5 | in order | 6 | - |
| 8 | 6 and 7 were skipped: a gap | 9 | 6, 7 |
| 6 | below 9, and missing: late. Cross it out | 9 | 7 |
| 8 | below 9, and not missing: a repeat | 9 | 7 |
| 10 | 9 was skipped | 11 | 7, 9 |

The usual mistake is in the third line: to expect 7, because 6 has just come. But 8 was here before, so the receiver still expects 9. If it expected 7, it would take the second 8 for a new number.

**One limit.** Strangers can send to this port too. A single datagram with the number 4,000,000,000 would make us store four billion missing numbers. So a number more than 1000 beyond the expected one is ignored, and neither value changes. Say 2000 comes after the 10: the receiver still expects 11, and 7 and 9 are still missing. If 12 comes next, it skips only the 11. A limit belongs to every number that comes from outside, as in module 09.

## See it in C++

```cpp
// Sequence numbers: how a receiver notices loss, repeats and overtaking.
// One datagram carries one number and nothing else: u32, big-endian.
//   numbered receive PORT                  reports; after the first number, 3 s of silence end it
//   numbered send ADDRESS PORT COUNT       sends COUNT numbered datagrams
#include <poll.h>
#include <sys/socket.h>

#include <chrono>
#include <cstdint>
#include <iostream>
#include <set>
#include <string>
#include <thread>

#include "nk/address.hpp"
#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

class Counter {
 public:
  void received(std::uint32_t number) {
    std::cout << number;
    if (number > next_ + max_gap) {   // a stranger, or nonsense: do not fill our memory for it
      std::cout << " (ignored)";
    } else if (number >= next_) {
      for (; next_ < number; ++next_) missing_.insert(next_);   // a gap: perhaps only late
      next_ = number + 1;
    } else if (missing_.erase(number) == 1) {
      ++late_;
      std::cout << " (late)";
    } else {
      ++repeated_;
      std::cout << " (again)";
    }
    std::cout << std::endl;
  }

  void summary() const {
    std::cout << "highest number " << next_ - 1 << ", late " << late_ << ", repeated " << repeated_
              << ", missing " << missing_.size() << ":";
    for (const std::uint32_t number : missing_) std::cout << " " << number;
    std::cout << "\n";
  }

  bool started() const { return next_ > 0; }

 private:
  static constexpr std::uint32_t max_gap = 1000;
  std::uint32_t next_ = 0;            // the number we expect now
  std::set<std::uint32_t> missing_;   // skipped, and not seen since
  int late_ = 0;
  int repeated_ = 0;
};

nk::UniqueFd open_socket() {
  nk::UniqueFd fd(::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0));
  if (!fd) nk::throw_errno("socket");
  return fd;
}

void receive(std::uint16_t port) {
  const nk::UniqueFd fd = open_socket();
  const nk::SocketAddress own = nk::resolve("127.0.0.1", port, SOCK_DGRAM).front();
  const std::string what = "bind " + own.to_string();   // before the call: it may change errno
  if (::bind(fd.get(), own.data(), own.length) < 0) nk::throw_errno(what);

  Counter counter;
  while (true) {
    pollfd waiter{fd.get(), POLLIN, 0};
    const int ready = ::poll(&waiter, 1, counter.started() ? 3000 : -1);
    if (ready < 0) nk::throw_errno("poll");
    if (ready == 0) break;
    std::uint8_t buffer[64];
    const ssize_t n = ::recvfrom(fd.get(), buffer, sizeof buffer, 0, nullptr, nullptr);
    if (n < 0) nk::throw_errno("recvfrom");
    if (n != 4) continue;   // not one of ours
    counter.received(nk::ByteReader(nk::ByteView(buffer, 4)).u32());
  }
  counter.summary();
}

void send(const std::string& address, std::uint16_t port, std::uint32_t count) {
  const nk::UniqueFd fd = open_socket();
  const nk::SocketAddress to = nk::resolve(address, port, SOCK_DGRAM).front();
  const std::string what = "send to " + to.to_string();
  for (std::uint32_t number = 0; number < count; ++number) {
    const nk::Bytes data = nk::ByteWriter().u32(number).take();
    if (::sendto(fd.get(), data.data(), data.size(), 0, to.data(), to.length) < 0) {
      nk::throw_errno(what);
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
  }
  std::cout << "sent " << count << " datagrams\n";
}

int main(int argc, char** argv) {
  const std::string mode = argc > 1 ? argv[1] : "";
  try {
    if (mode == "receive" && argc == 3) {
      receive(static_cast<std::uint16_t>(std::stoi(argv[2])));
    } else if (mode == "send" && argc == 5) {
      send(argv[2], static_cast<std::uint16_t>(std::stoi(argv[3])),
           static_cast<std::uint32_t>(std::stoul(argv[4])));
    } else {
      std::cerr << "usage: numbered receive PORT | send ADDRESS PORT COUNT\n";
      return 2;
    }
  } catch (const std::exception& problem) {
    std::cerr << "numbered: " << problem.what() << "\n";
    return 1;
  }
}
```

- `std::set` holds numbers in order, each at most once. `insert` adds one. `erase` returns how many it removed: 1 if the number was in the set, 0 if not.
- `received` is the example above as code. `next_` is the number that it expects, `missing_` holds the missing ones, and the first `if` is the limit.
- `if (n != 4) continue;` ignores what cannot be ours. For TCP the answer to bad input was "hang up". Here there is nothing to hang up, so we drop the datagram and go on.
- The receiver has no way of knowing that the sender has finished. Once a first number has arrived, it gives up after 3 seconds of silence. Before that, `poll` gets -1 and waits without a limit, so that you have time to start the sender. If every datagram is lost, end it with Ctrl-C.

## Run it

Three sessions: the receiver, the relay (20 % dropped, 10 % doubled, 15 % held back, seed 1), and the sender. Start them in this order:

```text
pi@sentinel:~/course/code $ ./build/m10/numbered receive 7020
```

```text
pi@sentinel:~/course/code $ ./build/m10/lossy_relay 7030 127.0.0.1 7020 20 10 15 1
```

```text
pi@sentinel:~/course/code $ ./build/m10/numbered send 127.0.0.1 7030 20
sent 20 datagrams
```

The receiver printed one number per line. Here they are side by side:

```text
0   2   2 (again)   1 (late)   3   4   6   8   7 (late)
10   9 (late)   11   15   13 (late)   17   17 (again)   18
highest number 18, late 4, repeated 2, missing 4: 5 12 14 16
```

The receiver ends by itself. The relay does not. Stop it with Ctrl-C when you have looked at its window, because the next lesson needs its port.

### Follow the first seven

How did `2   2 (again)   1 (late)` come about? The relay's window says what became of each datagram. Here are both windows together, for the numbers 0 to 6, in nine steps. After each step, look at the receiver's two values.

```visual
file: seven-datagrams.html
caption: The first seven datagrams, one event per step. Guess what the receiver prints, then press Step.
text: Three columns: the sender with the numbers 0 to 6, the relay with what it does to the datagram of this step and with one place each for a datagram held back and a dropped one, and the receiver with what it prints, in the order of arrival. Below stand the number that the receiver expects next and the numbers that are missing. A dashed line separates what really happened from what the receiver can know. There are nine steps.
  Step 1: 0 is passed on and arrives. The receiver expects 1.
  Step 2: 1 is held back in the relay. The receiver notices nothing.
  Step 3: 2 is sent twice, and its first copy arrives. It has overtaken 1. The receiver expects 3, and 1 is missing.
  Step 4: the second copy of 2 arrives and is printed as "2 (again)". This is the doubled one. The receiver still expects 3, and 1 is still missing.
  Step 5: the relay lets 1 go. It is printed as "1 (late)". The receiver still expects 3, and nothing is missing any more.
  Steps 6 and 7: 3 and 4 are passed on and arrive in order. The receiver expects 5.
  Step 8: 5 is dropped and stays in the relay. The receiver notices nothing and still expects 5.
  Step 9: 6 is passed on. The receiver expects 7, and 5 is missing.
  In step 3 and in step 9 the receiver is in the same position: one number is missing. 1 still came, and 5 never will. The receiver cannot tell the two apart.
```

```text
step  relay                prints     expects  missing
  1   0 passed on -------> 0             1       -
  2   1 held back                        1       -
  3   2 sent twice ------> 2             3       1
  4                ------> 2 (again)     3       1
  5   lets 1 go ---------> 1 (late)      3       -
  6   3 passed on -------> 3             4       -
  7   4 passed on -------> 4             5       -
  8   5 dropped                          5       -
  9   6 passed on -------> 6             7       5
```

("Lets 1 go" has no line in the relay's window. It happens as soon as another datagram has overtaken, or when nothing at all has arrived for 300 ms.)

In steps 4 and 5, both numbers are below 3, but only the 1 is missing. So the 2 is a repeat, and the 1 is late.

Now cover the relay's column and compare steps 3 and 9. Both times one number is missing. Yet 1 arrives two steps later, and 5 never does. **At the moment of the gap, late and lost look the same.** Only time can tell them apart, and how long to wait is your decision.

### The loss that nobody sees

The sender sent 20 datagrams, numbers 0 to **19**. How many were lost? Take the receiver's last line apart:

- `missing 4`: four gaps that nothing has filled. These four are lost.
- `late 4`: adds nothing. Those four were missing for a while, but they came and were crossed out.
- `highest number 18`: 19 did not come. Nothing came after it, so there was no gap to see. That is one more.

So five were lost: not four, and not 4 + 4.

> **Common mistake:** Believing that sequence numbers find every loss. They show gaps *between* messages. The last message can vanish without a trace, and so can all of them.

## What do you do about it?

It depends on what the data is for. That is the freedom UDP gives you:

| Data | Reasonable reaction |
|---|---|
| temperature every 2 seconds | ignore the loss; the next one is better than an old one |
| "ring 7 of the doorbell" | send it several times, ignore the repeats |
| question and answer | ask again |
| a file, a firmware update | use TCP |

If you find yourself building numbering, repeats, ordering and confirmation all together, stop. You are writing TCP again, and yours will be worse.

> **On the bench:** Run the receiver on the Pi and send without the relay, from a second Linux machine if you have one. Replace `127.0.0.1` in `receive` by `0.0.0.0` in the source first. Walk away with the Wi-Fi machine until the gaps begin.

## Check yourself

1. `sendto` returned 40 for a datagram of 40 bytes. What do you know?

<details><summary>Answer</summary>That the kernel accepted it for sending. Whether it left the machine, arrived, or was read by a program, you do not know.</details>

2. A receiver expects 12 and gets 14, then 13, then 14. What should it report?

<details><summary>Answer</summary>14: 12 and 13 are missing, and it now expects 15. 13: only late. 12 is still missing, and it still expects 15. The second 14: a repeat, and neither value changes.</details>

3. The sender restarts and begins again at 0. What does our `Counter` think?

<details><summary>Answer</summary>It takes the new numbers for old ones, until they pass the highest number so far. A number that it has seen counts as a repeat. A number that is still missing counts as late, so a new 1 closes the gap of an old, lost 1. Both are wrong. A restart needs its own mark, for example a random number chosen at each start. You will do that in the tutorial.</details>

## Recap

- Datagrams are lost mostly in full queues, and the sender gets no error.
- A sequence number shows gaps, repeats and overtaking, but never a lost last message.
- The right reaction depends on the data. Sometimes it is to do nothing.

For a question and its answer, doing nothing is not enough. The next lesson asks again.
