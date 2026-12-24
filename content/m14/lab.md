# Lab: lifeline, a device that nobody has to restart

## Goal

Write four small headers: `nk/timer.hpp`, `nk/signals.hpp`, `nk/backoff.hpp` and `nk/connect.hpp`. With them, the program `lifeline` comes to life. It connects to a hub, notices when the hub dies, hangs or vanishes, and comes back by itself with growing, random pauses. Yellow means "looking for the hub", green means "the hub answers".

## What you already have

- From lesson 1: the three timerfd calls, the rule that a first time of zero means "off", the 8-byte count.
- From lesson 2: `pthread_sigmask`, `signalfd`, `signalfd_siginfo`.
- From lesson 3: the drawing of a non-blocking `connect`, deadlines, the fair share.
- From lesson 4: the four keepalive options. From lesson 5: ceilings and jitter.
- Three small things you will see in the headers. `std::initializer_list<int>` is the type of a list in braces, such as `{SIGINT, SIGTERM}`; a `for` loop walks through it. `fd_.reset(number)` closes what a `UniqueFd` holds and gives it a new descriptor (module 02). `Clock::time_point` is a moment on the monotonic clock, and that is what a deadline is.
- `lab/starter/lifeline.cpp` is **complete**. Read it once before you start. It shows how your headers are used, and it runs on the loop and the `Connection` from module 13.

The TODOs are in `lab/starter/include/nk/`. An unfinished one throws and names itself. When you fill one in, delete its `throw`.

## Requirements

**`TimerFd`**

1. `arm(initial, interval)` fires once after `initial`, and then every `interval`. An interval of zero, the default, means "only once". `arm(0ms)` fires at once, and an interval given with it still counts. Arming again replaces the old setting. A negative time is passed on, and the kernel refuses it: `system_error` with `EINVAL`.
2. `acknowledge()` returns how often the timer has fired since the last call, and makes the descriptor quiet. It returns 0 if the timer has not fired. After `EINTR` it reads again. Any other error is a `system_error`.

**`SignalFd`**

3. The constructor blocks exactly the given signals, *in addition to* those already blocked, and keeps the old mask in `previous_`. The destructor (given) puts that mask back. The descriptor is non-blocking and close-on-exec. If `signalfd` fails, the old mask must be back before the exception leaves, and the exception carries the error of `signalfd`.
4. `read_signal()` returns the number of the next waiting signal, or `nullopt` if there is none. `EINTR` and other errors as in 2.

**`Backoff`**

5. The ceiling of the first delay is `base`. Each further call of `next()` doubles it, up to `max`. The result is random between half the ceiling and the ceiling, both included, drawn from `random_`. Any number of calls and any `max` must work without overflow, even `std::chrono::milliseconds::max()`. `next()` also counts the attempt.

**`connect.hpp`**

6. `wait_ready(fd, events, deadline)` returns true as soon as `poll` reports anything for `fd`, also an error (`POLLERR`) or a hang-up (`POLLHUP`). It returns false at the deadline, never earlier. If the deadline has already passed, it still looks once. `EINTR` does not end the waiting and does not extend it. Other failures of `poll` are a `system_error`.
7. `connect_until(fd, address, deadline)` returns 0 when connected, otherwise an `errno` value: the real reason, or `ETIMEDOUT` at the deadline. If a signal interrupts `connect` (`EINTR`), the attempt goes on in the background, exactly as with `EINPROGRESS`. The function does not throw for a failed connection.
8. `tcp_connect_timeout(host, port, timeout)` tries all addresses in order and returns the first connected socket, blocking and close-on-exec. `timeout` is the limit for all addresses together, and each gets a fair share of what is left. An address whose socket cannot even be created is skipped. If none works, it throws `system_error` with the last error and the text `connect to HOST:PORT` (this line is given), and no descriptor stays open.
9. `enable_keepalive(fd, idle_s, interval_s, count)` sets the three numbers and switches keepalive on.

## Suggested path

Work through the TODOs in order. After each step, the line `n/N passed` of the test program should show:

| Step | File | Test program | Then |
|---|---|---|---|
| TODO 1 | `timer.hpp` | `test_timer` | 6/11 |
| TODO 2 | `timer.hpp` | `test_timer` | 11/11 |
| TODO 3 | `signals.hpp` | `test_signals` | 4/9 |
| TODO 4 | `signals.hpp` | `test_signals` | 9/9 |
| TODO 5 | `backoff.hpp` | `test_backoff` | 5/5 |
| TODO 6 | `connect.hpp` | `test_connect` | 4/15 |
| TODO 7 | `connect.hpp` | `test_connect` | 8/15 |
| TODO 8 | `connect.hpp` | `test_connect` | 14/15 |
| TODO 9 | `connect.hpp` | `test_connect` | 15/15 |

`test_lifeline` starts the whole program and needs all nine. It goes from 0/2 to 2/2 at the end.

## Hints

<details><summary>TODO 1: what is given, what is left?</summary>
<code>to_timespec()</code> splits milliseconds for you, and <code>set()</code> talks to the kernel. You fill <code>it_value</code> and <code>it_interval</code>, and then deal with the case <code>initial.count() == 0</code>.
</details>

<details><summary>TODO 2 and 4: the shape of the loop</summary>
<code>while (::read(…) &lt; 0) { … }</code>. Inside: leave for <code>EAGAIN</code>, throw for everything that is not <code>EINTR</code>. For <code>EINTR</code> do nothing, and the loop reads again.
</details>

<details><summary>TODO 3: in which order?</summary>
Block, create, check. <code>fd_.reset(::signalfd(…))</code> hands the descriptor over. If <code>fd_</code> is empty: save <code>errno</code>, call <code>restore()</code>, put <code>errno</code> back, then <code>throw_errno</code>.
</details>

<details><summary>TODO 5: how do I double without overflow?</summary>
The end of lesson 5 explains it, below "Common mistake". Loop <code>attempts_</code> times, and leave the loop when <code>ceiling</code> has reached <code>max_</code>. Before doubling, compare with <code>max_ / 2</code>: if the ceiling is larger, the double would be above the maximum, so take <code>max_</code>.
</details>

<details><summary>TODO 5: the type for the distribution</summary>
<code>std::uniform_int_distribution&lt;std::chrono::milliseconds::rep&gt;</code>. <code>rep</code> is the integer type inside <code>milliseconds</code>, the one that <code>count()</code> returns.
</details>

<details><summary>TODO 6: poll returned 0. Is it over?</summary>
Hand <code>wait_ms</code> to <code>poll</code> as <code>static_cast&lt;int&gt;(wait_ms)</code>. If the answer is 0, ask the clock. The waiting time is capped at one hour, so 0 can also mean "an hour has passed". Only <code>Clock::now() &gt;= deadline</code> decides.
</details>

<details><summary>TODO 7: the test says 0, but the port is closed</summary>
You stopped at "writable". Ask <code>getsockopt(fd, SOL_SOCKET, SO_ERROR, …)</code>, and return what it wrote into your <code>int</code>.
</details>

<details><summary>TODO 8: computing the share</summary>
<code>(deadline - now) / static_cast&lt;int&gt;(addresses.size() - i)</code>. Take <code>now</code> afresh in each round. The deadline of this one attempt is <code>now + share</code>.
</details>

<details><summary>test_connect stops with "still not finished after 40 seconds"</summary>
Your socket is blocking, so <code>connect</code> itself waits for two minutes. <code>SOCK_NONBLOCK</code> belongs into the call of <code>socket()</code>.
</details>

## Test it

```text
pi@sentinel:~/course/code $ ./check.sh 14
pi@sentinel:~/course/code $ SAN=1 ./check.sh 14
```

It is done when five programs pass: 5/5, 15/15, 2/2, 9/9 and 11/11. The tests need about ten seconds, because some of them really wait. They use a silent port like the one in lesson 3, and they play signals and failures that are hard to cause by hand. If one of your calls never returns, the test gives up after 40 seconds and says what to look at.

## On the bench

The hub must run on another machine, so that you can lose it. Any program that sends back what it receives will do, because `lifeline` accepts any whole frame as a sign of life. On your laptop, save this as `echo.py` and start it with `python3 echo.py`:

```python
import socketserver

class Echo(socketserver.BaseRequestHandler):
    def handle(self):
        while data := self.request.recv(1024):
            self.request.sendall(data)

socketserver.ThreadingTCPServer.allow_reuse_address = True
socketserver.ThreadingTCPServer(("0.0.0.0", 5140), Echo).serve_forever()
```

On the Pi, with your laptop's address:

```text
pi@sentinel:~/course/code $ cmake -S m14-timers-signals -B build/m14
pi@sentinel:~/course/code $ cmake --build build/m14 -j2
pi@sentinel:~/course/code $ ./build/m14/lab_lifeline 192.168.1.20 5140
```

1. **Stop the hub** with Ctrl-C, wait a while, start it again. Red and yellow together mean "waiting for the next attempt". Press the button to try at once. It skips this one wait only: the backoff keeps its count, and if the attempt fails, the next delay is as long as it would have been anyway.
2. **Pull the Pi's network cable.** Your SSH window freezes, because it uses the same cable. That is the point: the LEDs are now your only view. Within about four seconds green gives way to yellow and red. Plug the cable in again within a minute. Green returns by itself, and the SSH window wakes up and shows what you missed.
3. **Ctrl-C** at the end: all LEDs off.

If your Pi uses Wi-Fi, take the laptop off the network instead. Do not switch off the Pi's own Wi-Fi over SSH: you could not switch it on again. And if the SSH session dies, `lifeline` dies with it (`SIGHUP`). Module 21 makes it independent of any window.

> **Safety:** `echo.py` accepts connections from your whole network. Run it at home only, and stop it afterwards.

## Stretch goals

- Connect *inside* the loop: register the non-blocking socket for `EPOLLOUT`, and use a `TimerFd` as the limit. The button then works during an attempt, too.
- Block `SIGHUP` as well, and let it mean "connect again now".
- Print once an hour how many seconds the device was online. Which clock do you use?
