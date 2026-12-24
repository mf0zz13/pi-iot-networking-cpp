# Lab: a loop, a connection and one shared lamp

## Goal

Finish the three headers that carry every server and device in the rest of the course: `nk/nonblocking.hpp`, `nk/event_loop.hpp` and `nk/connection.hpp`. Then put the breadboard into the same loop: a lamp that the button *and* every network client can switch, and everybody hears about it.

This is the longest lab so far: plan about 75 minutes.

## What you already have

Everything is in `~/course/code/m13-epoll/lab/starter/`. Functions marked `GIVEN` are finished. Read them. They call yours.

| File | Given | Yours |
|---|---|---|
| `include/nk/nonblocking.hpp` | `write_nonblocking`, `detail::io_failure` | TODO 1, 2 |
| `include/nk/event_loop.hpp` | `add`, `modify`, `run`, `stop` | TODO 3, 4 |
| `include/nk/connection.hpp` | states, reading, `fail`, `update_interest`, `close_after_flush` | TODO 5 to 8 |
| `switchboard.hpp` | everything except the button | TODO 9 |
| `switchboard.cpp` | the `main` program | nothing |

`IoResult` is what lesson 1's table looks like as a type: a status (`Ok`, `WouldBlock`, `Closed`) and a `count`, which is 0 unless the status is `Ok`.

Three names in the given part of `event_loop.hpp` may be new to you. `std::unordered_map` is used like `std::map`, but it keeps its entries in no particular order. `std::clamp` pushes a number into a range, and `INT_MAX` is the largest `int`. Together they turn any timeout into one that `epoll_wait` accepts.

## Requirements

**nonblocking.hpp**

1. `set_nonblocking(fd)` switches on `O_NONBLOCK` and leaves all other flags as they were. A failure is a `system_error`.
2. `read_nonblocking(fd, buffer)`: data is `Ok` with the count, end of input is `Closed`. After `EINTR` it reads again. Every other error goes to `detail::io_failure("read")`. That function turns `EAGAIN` into `WouldBlock` and a lost client into `Closed`, and throws for bugs in our own program. (The check for an empty buffer is given.)

**event_loop.hpp**

3. `remove(fd)` takes the descriptor off the kernel's list and forgets its handler. A descriptor that is not in the loop is ignored. The error of `epoll_ctl` is ignored too.
4. `run_once` calls the handler of each reported descriptor with the event bits, and returns `true` if at least one handler ran.
   - A handler may remove itself and go on using its captures.
   - If an earlier handler of the same turn removed a descriptor, its event is skipped. The same holds if the number now belongs to a newer registration: compare the generation.

**connection.hpp**

5. `create` registers the connection so that the *loop* keeps it alive. The caller may throw the returned pointer away.
6. `close()` works at most once; further calls do nothing. `on_close` runs exactly once. Inside it `open()` is false and `fd()` is still valid. The object stays alive until `close()` returns.
7. `send()` never waits.
   - It does nothing if the connection is not open.
   - New bytes never overtake bytes that are still waiting.
   - Exactly `max_buffered` waiting bytes are allowed. One more, and the connection fails: `open()` is false at once, and `on_close` follows in a later turn, never from inside `send()`.
8. When the socket has room, the waiting bytes go out in order. Once nothing is waiting, the loop is at rest. After `close_after_flush()`, the connection closes when the last byte has been handed over.

**The switchboard.** Clients send lines:

| Line | Answer |
|---|---|
| (on connecting) | `lamp on` or `lamp off` |
| `on`, `off` | switches the lamp; *everybody* gets `lamp on (client 8)` or `lamp off (client 8)` |
| `who` | `online 2` |
| `quit` | `bye`, then the connection closes |
| anything else | `ERR say on, off, who or quit` |

The green LED is on while at least one client is connected. The lamp stays as it is when somebody leaves. A line of more than 128 characters gets `ERR line too long`, and the connection closes. All of this is given; your part is the button:

9. The lamp is the yellow LED. Each press of the button switches it to the opposite of what it shows *now*, whoever changed it last, and everybody gets `lamp on (button)` or `lamp off (button)`. Letting go does nothing.

## Suggested path

Do the TODOs in the order of their numbers. In `connection.hpp`, TODO 7 stands above TODO 6; do 6 first. When you start one, delete its `throw`. Read the lesson again before each group:

| TODO | Read again |
|---|---|
| 1, 2 | lesson 1: the flags, and the table with the four answers of `read()` |
| 3, 4 | lesson 3: the three traps. Lesson 4: "The loop as the owner" |
| 5 | lesson 6: "Checking in" |
| 6 | lesson 6: "Checking out", the table with the six steps |
| 7, 8 | lesson 5: the five rules. Lesson 6: "send(), in numbers" |
| 9 | tutorial, step 1 |

Run `./check.sh 13` after each. Passing checks per test program:

| After TODO | nonblocking | event_loop | connection | switchboard |
|---|---|---|---|---|
| 2 | 6/6 | 0/7 | 0/11 | crashes |
| 4 | 6/6 | 7/7 | 0/11 | 0/5 |
| 5 | 6/6 | 7/7 | 1/11 | crashes |
| 6 | 6/6 | 7/7 | 4/11 | 0/5 |
| 7 | 6/6 | 7/7 | 7/11 | 2/5 |
| 8 | 6/6 | 7/7 | 11/11 | 2/5 |
| 9 | 6/6 | 7/7 | 11/11 | 5/5 |

"Crashes" means a line such as `terminate called ... TODO 3`: a destructor has reached a function that is not written yet. That is expected at those two points. The best place for a break is after TODO 4.

## Hints

<details><summary>TODO 2: the order of the checks</summary>
As in module 07's <code>recv_some</code>: a loop around <code>::read</code>, positive first, then zero. What is left is an error. If it is not <code>EINTR</code>, <code>return detail::io_failure("read");</code>.
</details>

<details><summary>TODO 3: what is in entries_?</summary>
A table from descriptor to <code>Entry</code>. <code>entries_.find(fd)</code> gives a position, and <code>entries_.end()</code> means "not found". <code>it->second</code> is the <code>Entry</code>, with <code>generation</code> and <code>handler</code>. <code>entries_.erase(it)</code> removes it.
</details>

<details><summary>TODO 4: taking the key apart</summary>
Lesson 3, trap 3. The descriptor is <code>static_cast&lt;int&gt;(event.data.u64 &amp; 0xFFFFFFFF)</code>. The generation is the same number shifted right by 32. "Skip" is <code>continue</code>.
</details>

<details><summary>TODO 4: the test ends with "Segmentation fault"</summary>
The handler was destroyed while it was running, or you called one that is gone. Copy the entry's <code>shared_ptr</code> into a local variable before the call, and call through the local one: <code>(*handler)(event.events);</code>.
</details>

<details><summary>TODO 5: what must the lambda capture?</summary>
The <code>shared_ptr</code> itself, by value: <code>[connection]</code>. Inside it, <code>connection->handle(events)</code> is allowed although <code>handle()</code> is private: the lambda is written in a member function. With a reference or a bare pointer nobody owns the object once <code>create</code> has returned.
</details>

<details><summary>TODO 6: all tests pass, but SAN=1 reports heap-use-after-free</summary>
<code>loop_.remove()</code> destroys the handler, and with it perhaps the last share of this object. Take one of your own first: <code>const auto self = shared_from_this();</code>.
</details>

<details><summary>TODO 7: how do I drop the bytes that were taken?</summary>
<code>data = data.subspan(result.count);</code> as in <code>send_all</code>. If the status is <code>WouldBlock</code>, the count is 0, and nothing changes. You need no special case.
</details>

<details><summary>TODO 7: checking the limit</summary>
How much room is left? <code>max_buffered_ - output_.size()</code>. Compare the size of the rest with that.
</details>

<details><summary>TODO 8: the client gets too much, or the loop never rests</summary>
Too much: erase what was taken from the front, <code>output_.begin()</code> to <code>output_.begin() + static_cast&lt;std::ptrdiff_t&gt;(result.count)</code>. (<code>std::ptrdiff_t</code> is the signed number type for distances between two positions. The cast avoids a warning.) Never at rest: <code>update_interest()</code> is not called after the buffer has become empty.
</details>

<details><summary>TODO 9: where have I seen this?</summary>
In <code>on_button()</code> of the tutorial. New here: the lamp's state is <code>bench_.yellow->get()</code>. Do not keep a copy of it.
</details>

## Test it

```text
pi@sentinel:~/course/code $ ./check.sh 13
pi@sentinel:~/course/code $ SAN=1 ./check.sh 13
```

The second run is not optional in this module. Lifetime bugs often look like success in the first one.

## On the bench

```text
pi@sentinel:~/course/code $ cmake -S m13-epoll -B build/m13
pi@sentinel:~/course/code $ cmake --build build/m13 -j2
pi@sentinel:~/course/code $ ./build/m13/lab_switchboard
Listening on 127.0.0.1:5132
```

Connect twice with `nc 127.0.0.1 5132`, once from the laptop through a tunnel. Type `on` on the laptop: the yellow LED lights up. Press the button: it goes out, and both windows say so. This is what one client saw in a simulated run:

```text
lamp off
lamp on (button)
who
online 2
off
lamp off (client 8)
quit
bye
```

Then freeze one client with Ctrl-Z and go on pressing.

> **Safety:** The second argument `0.0.0.0` lets your whole network switch the lamp, without a password. Only at home, and not for long.

Without the breadboard: `NK_SIM=1 ./build/m13/lab_switchboard`, and Enter presses the button.

## Stretch goals

- Add a command `temp` that answers with `bench.temperature->read()`. How long does the loop stand still for it? Measure with `steady_clock`.
- Count the presses that last longer than a second, and tell the clients. `EdgeEvent::timestamp_ns` from module 03 is there for that.
