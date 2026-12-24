# When the whole is ill

**Where we are.** You know the order of work: eight steps, always running. Sooner or later a step will not work, although each part passed its tests. In one part you can read until you see the mistake. Between seven parts, reading alone takes too long. You need a way to make the search small first.

## Cut the way in half

A doctor who hears "I don't feel well" does not begin with an operation. The questions go from outside to inside: since when, where, what happens if I press here? Each answer rules out a part of the body.

For a device, follow one reading along the drawing from lesson 2, and look for **the last place where it was still right**. Every place has a window:

| Place | Window | What you see |
|---|---|---|
| state | the LEDs | is it online at all? |
| sensor | press the button, read the log | the value, now |
| clock | `ls /run/systemd/timesync/` | no file `synchronized`: readings have no date yet, and do not even count as waiting |
| outbox | `waiting` on the status page | grows: nothing gets confirmed |
| uplink | `ss -tnp` | is there a TCP connection, and to whom? |
| MQTT | `mqtt_tap` from module 17 | each packet, in both directions |
| broker | `mosquitto_sub -v`, the broker's log | what really arrived |

Begin in the middle, not at one end. `waiting` is a good first look. If it grows, the mistake is on the right side of the outbox. If it is 0 and nothing arrives, look at `delivered`. If that number grows, the broker has the readings, so look at what you are watching with. If it stands still, no reading has reached the outbox: suspect the sensor or the clock.

## First suspect: your instrument

A real case from our own bench. The broker was stopped for about ten seconds and came back. `mosquitto_sub`, which had been running all the time, showed this (shortened):

```text
sentinel/sentinel-01/telemetry {… "value":22,    … 1798136501238}
sentinel/sentinel-01/status offline
sentinel/sentinel-01/status online
sentinel/sentinel-01/telemetry {… "value":22.827, … 1798136513238}
```

There are two seconds between readings, so five of them are missing. Has the outbox failed? The page said `"waiting":0,"dropped":0`. A second subscriber, started right after the broker, had seen all five. The first `mosquitto_sub` had lost its connection as well, and it came back *after* the device had delivered. The device was right. The witness had been out of the room.

> **Common mistake:** Trusting the tool more than the program because the tool is older. To record without holes, a subscriber needs a session that the broker remembers: `mosquitto_sub -c -i logbook -q 1 …`. Even that works only if the broker itself keeps its sessions over a restart.

## Second suspect: the loop

The device reacts slowly, or the processor is warm. `top` shows 27 % for a program that should sleep. Count its system calls for a moment, with `strace` from module 01:

```text
$ timeout -s INT 10 strace -c -p $(pgrep -x lab_sentinel)
```

| Program | Time watched | Calls of `epoll_wait` |
|---|---|---|
| healthy | 10 s | 13 |
| ill | 2 s | 28861 |

A healthy loop sleeps. The ill one is woken again and again for the same event, because nobody takes the data away. Without `-c` you see which descriptor it is:

```text
$ strace -p $(pgrep -x lab_sentinel)
epoll_wait(6, [{events=EPOLLIN, data={u32=17, …}}], 64, -1) = 1
epoll_wait(6, [{events=EPOLLIN, data={u32=17, …}}], 64, -1) = 1
$ ss -ulnp | grep sentinel
UNCONN 0 0 0.0.0.0:7011 … (("lab_sentinel",pid=…,fd=17))
```

Descriptor 17 is UDP port 7011, so it is the beacon. Its handler did not read the datagram. Our loop is level-triggered: what is not read is reported again. Three commands, one line of code.

## Third suspect: who is standing inside whom?

This one exists only in assembled programs. Part A calls B, B calls the owner, and the owner destroys A. When everybody returns, A's function continues in an object that is gone.

In Sentinel the path looks like this:

```text
 loop
  '- client.process_readable()       PUBACK arrives
      '- device.acknowledged()       fine, next reading
          '- uplink.publish()        fails: connection broken
              '- device.handle(ConnectionLost)
                  '- destroys the client  <-- we are inside it!
```

## See it in C++

`demos/inside_out.cpp` has the same shape in small. `Line` is the part, `main` is the owner.

```cpp
// A part reports a problem to its owner, and the owner destroys the part, while the part's own
// function is still running. Every piece is fine on its own. Together they are a bug.
//   inside_out now         the owner destroys it at once: compile with -fsanitize=address
//   inside_out later       the part only makes a note, and the loop reports it on its next turn
#include <sys/epoll.h>

#include <chrono>
#include <functional>
#include <iostream>
#include <memory>
#include <string>

#include "nk/event_loop.hpp"
#include "nk/timer.hpp"

class Line {
 public:
  Line(nk::EventLoop& loop, std::function<void(const std::string&)> lost, bool later)
      : loop_(loop), lost_(std::move(lost)), later_(later) {
    loop_.add(report_.fd(), EPOLLIN, [this](std::uint32_t) {
      report_.acknowledge();
      const auto lost = lost_;                 // it may destroy us, and lost_ with us
      lost(reason_);
    });
  }
  ~Line() { loop_.remove(report_.fd()); }

  // Handles three packets. The second one is damaged.
  void receive() {
    for (int packet = 1; packet <= 3; ++packet) {
      if (packet == 2) fail("packet 2 is damaged");
      if (broken_) return;                     // with "now", this line reads memory that is gone
      ++handled_;
      std::cout << "handled packet " << packet << std::endl;
    }
  }

 private:
  void fail(const std::string& reason) {
    broken_ = true;
    reason_ = reason;
    if (later_) report_.arm(std::chrono::milliseconds(0));
    else lost_(reason);
  }

  nk::EventLoop& loop_;
  std::function<void(const std::string&)> lost_;
  nk::TimerFd report_;
  std::string reason_;
  bool later_;
  bool broken_ = false;
  int handled_ = 0;
};

int main(int argc, char** argv) {
  const bool later = argc > 1 && std::string(argv[1]) == "later";
  nk::EventLoop loop;
  std::unique_ptr<Line> line;
  line = std::make_unique<Line>(loop, [&](const std::string& reason) {
    std::cout << "owner: " << reason << ", I drop the line" << std::endl;
    line.reset();
  }, later);
  line->receive();
  if (line) loop.run_once(std::chrono::seconds(1));
  std::cout << (line ? "the line is still there" : "the line is gone") << std::endl;
}
```

- `now` calls the owner from the middle of `receive()`. After `line.reset()`, the check `if (broken_)` reads freed memory.
- `later` only makes a note and arms a timer with 0 ms. `receive()` returns, everybody goes home, and then the loop calls the owner. `Connection` in module 13 does the same when its buffer overflows, and `field_node` in module 20 when its connection breaks (`lost_`). In milestone 3 you write it yourself.

## Run it

```text
$ ./build/m22/inside_out now
handled packet 1
owner: packet 2 is damaged, I drop the line
the line is gone
```

It looks perfect. That is the nasty thing: freed memory usually still holds the old values, until some day it does not. With the memory checker from module 01:

```text
$ g++ -std=c++20 -g -fsanitize=address -I netkit/include \
      m22-capstone-build/demos/inside_out.cpp -o /tmp/inside_out
$ /tmp/inside_out now
==7159==ERROR: AddressSanitizer: heap-use-after-free on address …
READ of size 1 at 0x508000000071 thread T0
    #0 … in Line::receive() m22-capstone-build/demos/inside_out.cpp:32
    #1 … in main m22-capstone-build/demos/inside_out.cpp:63
```

`/tmp/inside_out later` prints the same three lines as before and no complaint. So run `SAN=1 ./check.sh 22` at the end of every milestone, not only at the very end.

## Fourth suspect: another world

"It works in my terminal, but not as a service." The program is the same, but the world is not: another user, other groups, no home folder, fewer rights.

There is one such trap in our plan. In module 20, `field_node` asked the kernel with `adjtimex()` whether the clock is set. The same call can also *set* the clock. The unit of module 21 allows no call that can do that, and the punishment is death on the spot. You can look it up without trying:

```text
$ systemd-analyze syscall-filter @clock
@clock
    # Change the system time
    adjtimex
    …
```

Sentinel therefore looks for the file `/run/systemd/timesync/synchronized`, which systemd touches after each successful look at an internet clock. The code is in `stamper.hpp`, and it is given. If a service of yours dies at once with `status=31/SYS` in its log, think of this page.

> **Pi 4B limit:** This question exists only because the Pi has no battery-backed clock. After every power cut the time is wrong until the network has corrected it.

> **On the bench:** While Sentinel runs, stop the broker and watch the page, `ss -tnp` and the LEDs together. Get to know how a *healthy* failure looks. Then you will recognise the other kind.

## Check yourself

1. The green LED is on, `waiting` is 0, `delivered` grows, and your `mosquitto_sub` shows nothing. Where do you look?

<details><summary>Answer</summary>At the subscriber. The broker confirms the readings, so they arrive there. Check the topic filter, the user and the access rules of <code>mosquitto_sub</code>.</details>

2. Why does the loop spin if a handler does not call `acknowledge()` on its timer?

<details><summary>Answer</summary>The timer's descriptor stays readable until somebody reads it. A level-triggered loop reports it on every turn.</details>

3. `fail()` arms a timer with 0 ms. Why not call the owner directly, if it is "at once" anyway?

<details><summary>Answer</summary>It is not the same moment. The timer is served on the next turn of the loop, when no function of the part is running any more.</details>

## Recap

- Follow one reading and find the last place where it was right. Suspect the instrument, too.
- `strace -c` shows a loop that spins, and `ss` tells you whose descriptor it is.
- Never destroy a part from inside its own call. Make a note, and let the loop do it.

You can build it and you can repair it. One question is left: when is it finished?
