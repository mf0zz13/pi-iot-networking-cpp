# Lab walkthrough: lifeline

Your version is right if `./check.sh 14` passes with and without `SAN=1`. Compare the decisions, not the spelling. The reference solution is in `m14-timers-signals/lab/solution/include/nk/`.

Four short files, and in each there is one line that people get wrong. We look for those lines.

## TODO 1: TimerFd::arm

```cpp
  void arm(std::chrono::milliseconds initial,
           std::chrono::milliseconds interval = std::chrono::milliseconds(0)) {
    itimerspec spec{};
    spec.it_value = to_timespec(initial);
    spec.it_interval = to_timespec(interval);
    // For the kernel an initial time of zero means "disarm". Our callers mean "at once".
    if (initial.count() == 0) spec.it_value.tv_nsec = 1;
    set(spec);
  }
```

With the two helpers that were given:

```cpp
  static timespec to_timespec(std::chrono::milliseconds ms) {
    timespec ts{};
    ts.tv_sec = static_cast<time_t>(ms.count() / 1000);
    ts.tv_nsec = static_cast<long>(ms.count() % 1000 * 1'000'000);
    return ts;
  }

  void set(const itimerspec& spec) {
    if (::timerfd_settime(fd_.get(), 0, &spec, nullptr) < 0) throw_errno("timerfd_settime");
  }
```

The special line is the `if`. A person who writes `arm(0ms)` wants the timer to fire now. The kernel reads the same zero as "switch off". One nanosecond is as good as now, and it is not zero. `lifeline` depends on this: its very first connection is `retry_.arm(0ms)`, so that the first attempt and all later ones take the same path.

**A wrong version people write:** the same function without the `if`.

```text
  FAIL  TODO 1: arm(0ms) means at once, not never
        arm(0ms) never fired. An it_value of zero switches a timerfd off
```

In the field this bug is nasty. The device starts, prints nothing and does nothing. There is no error, because nothing has failed.

## TODO 2: TimerFd::acknowledge

```cpp
  std::uint64_t acknowledge() {
    std::uint64_t expirations = 0;
    while (::read(fd_.get(), &expirations, sizeof expirations) < 0) {
      if (errno == EAGAIN) return 0;
      if (errno != EINTR) throw_errno("read timerfd");
    }
    return expirations;
  }
```

`EAGAIN` is not a failure here. It is the honest answer to "how often has it fired?": not at all. This happens in real programs. Two descriptors are ready in the same turn, the first handler re-arms the timer, and then the timer's own handler runs and finds nothing.

**A wrong version people write:** no line for `EAGAIN`. Then this harmless case ends the program:

```text
  FAIL  TODO 2: acknowledge returns 0 when the timer has not fired
        unexpected exception: read timerfd: Resource temporarily unavailable
```

## TODO 3: the SignalFd constructor

```cpp
  explicit SignalFd(std::initializer_list<int> signals) {
    sigset_t wanted;
    sigemptyset(&wanted);
    for (const int signal : signals) {
      if (sigaddset(&wanted, signal) < 0) throw_errno("sigaddset");
    }
    // The pthread functions return the error code instead of setting errno.
    errno = ::pthread_sigmask(SIG_BLOCK, &wanted, &previous_);
    if (errno != 0) throw_errno("pthread_sigmask");

    fd_.reset(::signalfd(-1, &wanted, SFD_NONBLOCK | SFD_CLOEXEC));
    if (!fd_) {
      const int error = errno;
      restore();   // a constructor that throws gets no destructor call, so clean up here
      errno = error;
      throw_errno("signalfd");
    }
  }

  void restore() { ::pthread_sigmask(SIG_SETMASK, &previous_, nullptr); }
```

The order is block, create, check. `SIG_BLOCK` *adds* to the mask, and `&previous_` keeps what was there before.

The careful part is the failure of `signalfd`. In module 02 you learned that a destructor cleans up. But the destructor belongs to a finished object, and a constructor that throws has not finished one. The members that are complete, such as `fd_`, are destroyed. `~SignalFd()` is not called. So whatever the constructor changed in the outside world, it must undo itself. `errno` is saved around `restore()`, because that is another system call.

**A wrong version people write:** throw directly.

```text
  FAIL  TODO 3: if signalfd fails, the old mask comes back and ...
        the constructor threw and left SIGUSR1 blocked. No destructor
        runs, so call restore() before you throw
```

**Another one:** `nullptr` in place of `&previous_`. With one object it even works. `previous_` is then an empty set, and "restore" unblocks everything, also what somebody else had blocked. The test with one object inside another finds it: `the inner object took away the block of the outer one`.

## TODO 4: read_signal

```cpp
  std::optional<int> read_signal() {
    signalfd_siginfo info{};
    while (::read(fd_.get(), &info, sizeof info) < 0) {
      if (errno == EAGAIN) return std::nullopt;
      if (errno != EINTR) throw_errno("read signalfd");
    }
    return static_cast<int>(info.ssi_signo);
  }
```

The same shape as TODO 2. "Nothing there" is an empty `optional`. Zero would work too, since no signal has the number 0, but the type says it better. `lifeline` uses it as `while (const auto number = signals.read_signal())`: read until nothing is left.

One consequence of `restore()` is worth knowing. A signal that arrived but was never read is still pending when the `SignalFd` disappears. At that moment it is unblocked, and it has its normal effect: the program ends. So keep the object alive until the end of `main`.

## TODO 5: Backoff::next

```cpp
  std::chrono::milliseconds next() {
    std::chrono::milliseconds ceiling = base_;
    // Doubling step by step, and stopping at max, cannot overflow. base * 2^attempts could.
    for (unsigned i = 0; i < attempts_ && ceiling < max_; ++i) {
      ceiling = ceiling > max_ / 2 ? max_ : ceiling * 2;
    }
    ++attempts_;
    std::uniform_int_distribution<std::chrono::milliseconds::rep> pick(ceiling.count() / 2,
                                                                       ceiling.count());
    return std::chrono::milliseconds(pick(random_));
  }
```

**A wrong version people write:** the formula from the text book.

```cpp
const auto ceiling = std::min(max_, base_ * (1 << attempts_));
```

It passes four of the five tests. Then:

```text
  FAIL  TODO 5: thousands of failures do not overflow
        call 32 gave -1637969303399 ms
```

A negative delay goes into `arm`, the kernel refuses it, an exception ends the program. And that after about 20 minutes offline, on a device that you wrote *because* it should survive being offline.

**A smaller mistake:** `std::min(max_, ceiling * 2)` in the loop. It is fine for every sensible maximum. The test uses the largest possible one, and there the product overflows before `min` can look at it. Comparing with `max_ / 2` first avoids the multiplication when it would be too big.

Look at what is *not* in this class: a clock, a timer, a `sleep`. It only calculates. That is why its tests need no time at all, and why you can use it with any loop.

## TODO 6: wait_ready

```cpp
inline bool wait_ready(int fd, short events, Clock::time_point deadline) {
  while (true) {
    // Round up. Rounding 0.4 ms down to 0 would turn the last bit of waiting into a busy loop.
    const auto left = std::chrono::ceil<std::chrono::milliseconds>(deadline - Clock::now());
    const auto wait_ms = std::clamp<std::chrono::milliseconds::rep>(left.count(), 0, 3'600'000);
    pollfd entry{fd, events, 0};
    const int count = ::poll(&entry, 1, static_cast<int>(wait_ms));
    if (count > 0) return true;    // also for an error: the next read or write will report it
    if (count < 0 && errno != EINTR) throw_errno("poll");
    if (count == 0 && Clock::now() >= deadline) return false;
  }
}
```

The time left is computed inside the loop, in each round. That is the whole point of a deadline. A signal costs one extra round and not one extra timeout.

**A wrong version people write:** `return count > 0;`. It treats an interruption as "time over":

```text
  FAIL  TODO 6: signals interrupt poll() again and again: ...
        gave up after 20 ms. EINTR means go round again, not time over
```

## TODO 7: connect_until

```cpp
inline int connect_until(int fd, const SocketAddress& address, Clock::time_point deadline) {
  if (::connect(fd, address.data(), address.length) == 0) return 0;
  // EINPROGRESS: the kernel has started the TCP handshake and works on it in the background.
  // After EINTR it does exactly the same.
  if (errno != EINPROGRESS && errno != EINTR) return errno;
  if (!wait_ready(fd, POLLOUT, deadline)) return ETIMEDOUT;
  // "Writable" only says that the attempt is over. SO_ERROR says how it ended.
  int error = 0;
  socklen_t size = sizeof error;
  if (::getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &size) < 0) return errno;
  return error;
}
```

It is the drawing from lesson 3, one line per box. The result is an `errno` value and not an exception, because the caller may have more addresses to try.

**A wrong version people write:** `return 0;` as soon as the socket is writable.

```text
  FAIL  TODO 7: a closed port gives ECONNREFUSED, long before ...
        returned 0 although the port is closed. Writable only means that
        the attempt is over: ask SO_ERROR
```

On your desk you would see "connected" and then a confusing error from the first `send`.

## TODO 8: tcp_connect_timeout

```cpp
inline UniqueFd tcp_connect_timeout(const std::string& host, std::uint16_t port,
                                    std::chrono::milliseconds timeout) {
  const std::vector<SocketAddress> addresses = resolve(host, port, SOCK_STREAM);
  const auto deadline = detail::Clock::now() + timeout;
  int last_error = 0;
  for (std::size_t i = 0; i < addresses.size(); ++i) {
    // Give every address a fair share of the time that is left. Otherwise a broken IPv6 route
    // uses up everything before the IPv4 address, which works, gets its turn.
    const auto now = detail::Clock::now();
    const auto share = (deadline - now) / static_cast<int>(addresses.size() - i);
    UniqueFd fd(::socket(addresses[i].family(), SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0));
    if (!fd) {
      last_error = errno;
      continue;
    }
    last_error = detail::connect_until(fd.get(), addresses[i], now + share);
    if (last_error == 0) {
      detail::set_blocking(fd.get());
      return fd;
    }
  }
  errno = last_error;
  throw_errno("connect to " + host + ':' + std::to_string(port));
}
```

`UniqueFd` does quiet work here. At the end of each round, and at each `continue`, the socket of a failed attempt is closed. Closing also cancels a handshake that is still running.

`deadline - now` is divided in every round, so an address that is refused quickly leaves its unused time to the others.

**A wrong version people write:** passing `deadline` in place of `now + share`. With one address nothing changes. With two:

```text
  FAIL  TODO 8: a silent first address does not use up the time ...
        two addresses and 6 seconds: the silent first one may use 3 of
        them, but it used 6006 ms
```

**The opposite mistake** gives each address the full time. Four silent addresses and a limit of 2 seconds then take 8. The caller asked for a limit and got a multiple of it.

**And one that is easy to miss:** no `set_blocking`. The socket works, until some code uses it with `recv_some` and gets `EAGAIN` for no visible reason.

## TODO 9: enable_keepalive

```cpp
inline void enable_keepalive(int fd, int idle_s = 30, int interval_s = 10, int count = 3) {
  const auto set = [fd](int level, int option, int value, const char* name) {
    if (::setsockopt(fd, level, option, &value, sizeof value) < 0) throw_errno(name);
  };
  set(IPPROTO_TCP, TCP_KEEPIDLE, idle_s, "TCP_KEEPIDLE");
  set(IPPROTO_TCP, TCP_KEEPINTVL, interval_s, "TCP_KEEPINTVL");
  set(IPPROTO_TCP, TCP_KEEPCNT, count, "TCP_KEEPCNT");
  set(SOL_SOCKET, SO_KEEPALIVE, 1, "SO_KEEPALIVE");
}
```

`set` is a lambda that lives only in this function. It captures `fd` and spares us four times the same five lines. The numbers go to the level `IPPROTO_TCP`, the switch to `SOL_SOCKET`. If you set the numbers and forget the switch, nothing complains and nothing is ever probed: `SO_KEEPALIVE was 0, expected 1`.

## How lifeline puts it together

Open `lifeline.cpp` again. This function is the heart of it:

```cpp
  void wait_for_retry(const std::string& reason) {
    show(true, true, false);
    const auto delay = backoff_.next();
    std::cout << reason << "\n  failure " << backoff_.attempts() << ", next try in "
              << delay.count() << " ms" << std::endl;
    retry_.arm(delay);
  }
```

Every failure ends here: refused, timed out, silent, closed, a name that DNS does not know. One function switches the LEDs, asks for a delay and arms one timer. When the timer fires, `connect()` runs. Nobody calls `connect()` directly, not even the button, which only arms the same timer with 0. The button does not touch the backoff either. After eight failures in a row, a press gives you one attempt now. If that fails, it is failure 9, and the next delay is again 30 to 60 seconds. A press says that you are impatient. It does not say that the hub is well.

Now find the call of `backoff_.reset()`. It is in `hear()`, behind the first frame from the hub, and not in `connect()`. We froze a hub with `kill -STOP` for 13 seconds and watched:

```text
online
the hub is silent
connection lost
  failure 1, next try in 826 ms
connecting to 127.0.0.1:5060
the hub is silent
connection lost
  failure 2, next try in 1438 ms
connecting to 127.0.0.1:5060
online
```

Each `connect` succeeded, because the frozen program's kernel accepted it. Still the second delay is longer than the first: the counter was not reset. When the hub woke up, one answer was enough for "online".

> **Pi 4B limit:** The connection limit of 2 seconds is a decision for this board. While `tcp_connect_timeout` waits, the loop stands still, and with it the button and Ctrl-C. On a device without a screen, a button that is dead for 2 seconds is a short annoyance. One that is dead for two minutes makes people pull the plug, and that is what damages SD cards.

## Where these headers go from here

| Module | Uses them for |
|---|---|
| 15 | `tcp_connect_timeout` under the HTTP client |
| 17 | a timer that keeps the MQTT connection alive |
| 20 | `Backoff` inside an explicit state machine, with the same LED meanings |
| 21 | `SIGTERM`, sent by the service manager when it stops or updates your program |
| 22 | Sentinel: all four, in one loop |

Your device now survives the loss of its hub, and nobody has to visit it. What it says to that hub is still our own private language. From module 15 on, it learns the ones that the internet speaks.
