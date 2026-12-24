# Prove that you are alive

**Where we are.** In lesson 1 systemd started your program and recorded how it ended. A crash is the easy case, because a dead process is hard to miss. In module 14 you met the harder one with network connections: the other side is gone, yet nothing tells you. A program can be in that state too. It is there, it has a process number, and its event loop has not turned since Tuesday.

## Restart, and why it is not enough

Two lines handle the crash:

```ini
Restart=on-failure
RestartSec=2
```

If the program ends with an exit code other than 0, or is killed by a signal, systemd waits two seconds and starts it again. If it ends with 0, or because you typed `systemctl stop`, it stays off.

Now think of a deadlock (module 12), or a `read` that waits forever. No exit, no exit code, no restart. From outside, the process looks calm.

Train drivers have the same problem. If a driver faints, the train doesn't stop by itself. So there is a pedal that must be pressed every few seconds. No press, and the brakes come on. Nobody has to find out what went wrong. Silence is enough.

> **Key term — watchdog:** a timer that acts unless it is reset in time. Resetting it is often called feeding or kicking the watchdog.

## The protocol: a few words to a socket

systemd wants to hear from your service, and the language is tiny. It sets the environment variable `NOTIFY_SOCKET` to the address of a socket. You send short texts there, one per datagram:

| Text | Meaning |
|---|---|
| `READY=1` | start-up is finished, I am working |
| `WATCHDOG=1` | still alive |
| `STOPPING=1` | I am shutting down on purpose |

The unit file must say that you will do this:

```ini
Type=notify
WatchdogSec=10
```

With `Type=notify`, `systemctl start` waits for your `READY=1`. If it does not come in time, the start has failed. So send it after you have opened the pins and read the sensor once, not in the first line of `main`. "Ready" is a promise.

`WatchdogSec=10` sets the pedal. systemd passes the limit to your program in `WATCHDOG_USEC`, in microseconds: 10000000. You send at **half** of the limit, every 5 seconds. One late message is then no disaster.

```text
READY=1                                 no message
   |                                    for 10 s
   v    5 s    5 s    5 s                    |
---+-----+------+------+---- hang ----+------v----+-----> time
         ^      ^      ^              .    SIGABRT |
         WATCHDOG=1, every 5 s                 +2 s: restart
```

When the limit passes, systemd kills the process with SIGABRT and treats that as a failure. `Restart=on-failure` does the rest.

A second variable, `WATCHDOG_PID`, names the process that is meant. Child processes inherit variables, and a helper program must not feed the watchdog for its parent. If the number is not yours, nobody is watching you.

## A socket whose address is a file

`NOTIFY_SOCKET` is not an IP address. It is a **Unix socket**: the same `socket`, `bind` and `sendto` as in module 10, but the address is a path, such as `/run/systemd/notify`. Only programs on the same machine can reach it. The address type is `sockaddr_un`, from `<sys/un.h>`:

```cpp
sockaddr_un address{};
address.sun_family = AF_UNIX;
// address.sun_path is an array of 108 chars for the path
```

The length you give to `sendto` needs care, because there are two kinds of name:

| `NOTIFY_SOCKET` | Kind | First byte of `sun_path` | Length counts |
|---|---|---|---|
| `/run/systemd/notify` | a file | `/` | the family, the path and its final zero |
| `@something` | an "abstract" name, no file | a zero byte instead of the `@` | the family and exactly the name |

For an abstract name every byte counts as part of the name. Pass `sizeof address`, and you ask for a name with ninety zeros at the end. Nobody has that name.

In code, the family part is written `offsetof(sockaddr_un, sun_path)`: the number of bytes in front of the path (module 04). On Linux that is 2. Two examples:

```text
/run/systemd/notify    2 + 19 characters + 1 zero  = 22
@something             2 + 10 characters           = 12
                           (the @ became a zero byte,
                            so the count stays 10)
```

If the variable is missing, nobody listens. That is normal when you start the program by hand, and it must never be an error.

> **Common mistake:** Feeding the watchdog from a thread of its own. That thread keeps sending while the main loop hangs, and you have built a pedal with a brick on it. The message has to come from the loop that does the work.

## See it in C++

The demo `alive.cpp` reports for duty, feeds the watchdog four times, and then hangs:

```cpp
// Reports for duty, proves four times that it is alive, and then hangs.
#include <unistd.h>

#include <chrono>
#include <thread>

#include "nk/log.hpp"
#include "nk/sd_notify.hpp"

int main() {
  using namespace std::chrono_literals;
  std::this_thread::sleep_for(1s);   // pretend: open the pins, read the sensor once
  nk::sd_notify("READY=1");

  const auto interval = nk::watchdog_interval();
  if (!interval) {
    nk::log(nk::LogLevel::Info, "nobody is watching me");
    return 0;
  }
  nk::log(nk::LogLevel::Info, "reporting every " + std::to_string(interval->count()) + " ms");
  for (int i = 0; i < 4; ++i) {
    std::this_thread::sleep_for(*interval);
    nk::sd_notify("WATCHDOG=1");
  }
  nk::log(nk::LogLevel::Warning, "now I hang");
  while (true) ::pause();   // the process exists, uses no CPU, and does nothing useful
}
```

You will write `nk::sd_notify` and `nk::watchdog_interval` in the lab. Until then, the demos and the tutorial use the finished headers in `netkit/include`. `watchdog_interval()` returns half of the limit, or `std::nullopt` if there is no watchdog.

The other end of the conversation is no magic either. `demos/tiny_systemd.cpp` plays systemd for one program. The heart of it is a loop you could have written in module 10:

```cpp
  while (true) {
    pollfd waiting{socket.get(), POLLIN, 0};
    if (::poll(&waiting, 1, limit_ms) == 0) break;   // silent for too long
    char message[256];
    const ssize_t size = ::recv(socket.get(), message, sizeof message, 0);
    if (size > 0) say("got " + std::string(message, static_cast<std::size_t>(size)));
  }
  say("nothing for " + std::string(argv[1]) + " s: killing it");
  ::kill(child, SIGKILL);
```

Above the loop, the file creates the socket, sets the two variables and starts the program. Read it if you are curious how one process starts another; you won't need that in the lab.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m21/tiny_systemd 2 ./build/m21/alive
reporting every 1000 ms
1 s  got READY=1
2 s  got WATCHDOG=1
3 s  got WATCHDOG=1
4 s  got WATCHDOG=1
now I hang
5 s  got WATCHDOG=1
7 s  nothing for 2 s: killing it
```

The two programs print independently, so "now I hang" may appear before or after its neighbour. Now the real one, with a limit of 4 seconds:

```text
$ sudo systemd-run --unit=alive -p Type=notify -p WatchdogSec=4 \
       $PWD/build/m21/alive
$ journalctl -u alive -f -o cat
Starting alive.service - /home/pi/course/code/build/m21/alive...
reporting every 2000 ms
Started alive.service - /home/pi/course/code/build/m21/alive.
now I hang
alive.service: Watchdog timeout (limit 4s)!
alive.service: Killing process 188 (alive) with signal SIGABRT.
alive.service: Main process exited, code=killed, status=6/ABRT
alive.service: Failed with result 'watchdog'.
```

"Starting" and "Started" are two different lines. Between them systemd waited for `READY=1`.

## And who watches systemd?

If the kernel locks up, systemd is stuck too. The processor chip of the Pi has a watchdog of its own for this. It is a counter in hardware. When it runs out, the chip resets, whatever the software is doing.

| | systemd's watchdog | hardware watchdog |
|---|---|---|
| Lives in | process 1 | the processor chip |
| Fed by | your event loop | systemd |
| Switched on by | `WatchdogSec=` in your unit | `RuntimeWatchdogSec=` in systemd's own settings |
| When it runs out | your service restarts, in seconds | the whole Pi resets |
| Longest time | what you like | 15 seconds |

> **Pi 4B limit:** The hardware counter holds 20 bits and runs at 65536 ticks per second. That makes just under 16 seconds, and it is quoted as 15. Newer kernels accept a longer time, such as one minute, and then feed the chip themselves in between. But the chip never waits longer than its own limit. We ask for 15, which the hardware can do alone.

Together they form a chain. Your loop feeds systemd, and systemd feeds the chip. Each link watches the one that depends on it, and the mildest cure comes first.

Your program could open `/dev/watchdog` and feed the chip itself. Don't. Then a hang in your code would reboot the whole Pi, which takes half a minute and is hard on the card, where a restart of one service takes two seconds.

> **On the bench:** Look at what your Pi does now: `systemctl show -p RuntimeWatchdogUSec`. 0 means off. Some Raspberry Pi OS images arrive with a value already set. You will set it in the tutorial.

## Check yourself

1. A service has `WatchdogSec=30`. What does `WATCHDOG_USEC` contain, and how often should the service report?

<details><summary>Answer</summary>30000000, because it is in microseconds. Report every 15 seconds, half of the limit.</details>

2. Your event loop calls a function that blocks for 12 seconds while a TLS connection is being set up. `WatchdogSec` is 10. What happens?

<details><summary>Answer</summary>The loop cannot send in that time, so systemd kills a healthy program. Either the longest legal pause gets shorter, or the limit gets longer. The limit must be larger than the slowest thing the loop may do.</details>

3. The kernel crashes. Does `WatchdogSec=` help?

<details><summary>Answer</summary>No. systemd is a program, and it stops with the kernel. The hardware watchdog is no longer fed and resets the Pi within 15 seconds.</details>

## Recap

- `Restart=on-failure` handles a program that died. A watchdog handles one that hangs.
- `READY=1` when you really are ready, `WATCHDOG=1` from the working loop at half of the limit.
- Your loop feeds systemd, systemd feeds the chip, and the chip waits 15 seconds at most.

The service now comes back from anything. That is good news for you, and also for somebody who has taken it over. Next you limit what it may touch.
