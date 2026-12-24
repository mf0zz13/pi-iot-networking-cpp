# Signals as events: leaving politely

**Where we are.** In module 07 you met signals as a nuisance: they interrupt a call, `errno` is `EINTR`, you call again. In module 09 you saw a worse effect. Stop a node with Ctrl-C while an LED is on, and the LED may stay on, because no cleanup code ran. This lesson turns the interruption into an ordinary event in your loop.

## A tap on the shoulder

A signal is a tap on the shoulder. It carries almost no information, only a number. You cannot choose when it comes.

> **Key term — signal:** a small numbered notice that the kernel delivers to a process. It is sent by the kernel itself, by a key such as Ctrl-C, or by another program. For each number there is a default reaction, and for most that is: end the process.

| Signal | Number | Sent by | Default |
|---|---|---|---|
| `SIGINT` | 2 | Ctrl-C | end |
| `SIGTERM` | 15 | the `kill` command; Linux when it shuts down | end |
| `SIGHUP` | 1 | the terminal, when it closes (your SSH session ends) | end |
| `SIGTSTP` | 20 | Ctrl-Z | freeze |
| `SIGCONT` | 18 | the shell command `fg` | wake up |
| `SIGKILL` | 9 | `kill -9` | end, always |

`kill` has an unfortunate name. It sends any signal, and by default the polite one: `kill 1234` sends `SIGTERM` to process 1234. The program may tidy up first. `kill -9 1234` does not ask. No program can catch or block `SIGKILL`.

> **Key term — graceful shutdown:** when asked to stop, a program finishes what it must, switches its hardware into a safe state, closes its connections, and then ends by itself with exit code 0.

For a device this is not a nicety. Nobody stands next to it. When the Pi shuts down or your program is replaced by a newer version, `SIGTERM` is the only warning.

## Why not a signal handler?

The old way is to give the kernel a function: "call this when the signal comes". The kernel then interrupts your program between any two machine instructions, runs the function, and continues.

Between *any* two. Your program may be in the middle of `std::cout <<` or halfway through a `new`. If the handler prints or allocates too, it finds half-finished data. Only a short list of functions is safe there (`man 7 signal-safety`), and almost everything you like in C++ is not on it: no `std::cout`, no `std::string`, no exceptions.

So we don't use one. We do two things instead:

1. **Block** the signals. A blocked signal is not lost. The kernel keeps it for us, and we say that it is *pending*.
2. Ask for a descriptor that becomes readable while one is pending.

> **Key term — signalfd:** a descriptor from which a program reads its pending signals. Each `read` delivers one signal as a small struct, `signalfd_siginfo`. The field `ssi_signo` is its number.

```text
 Ctrl-C
   |
   v
 kernel: is SIGINT blocked?
   |
   +-- no ---> default reaction: the process ends
   |
   +-- yes --> pending ---> signalfd is readable
                                 |
                                 v
                           epoll_wait returns,
                           your handler reads it
                           and calls loop.stop()
```

Both steps are needed. With a signalfd but without blocking, Ctrl-C still kills the program. That is the most common bug with signalfd.

## The rules of blocking

The set of blocked signals is called the **signal mask**, and it belongs to a thread, not to the process. A new thread inherits the mask of the thread that starts it.

A signal for the process goes to *any* thread that does not block it. If one thread has the old mask, the signal finds that thread, and the whole program ends. So block the signals at the very start of `main`, before the first `std::thread`. Then all threads inherit the block.

One more property: signals do not queue. Press Ctrl-C five times while the program is busy, and one `SIGINT` is pending, not five. Two *different* signals are kept separately. So read until nothing is left, and never count signals.

## See it in C++

`demos/polite_exit.cpp` blinks the green LED until it is asked to stop. With the word `rude` it leaves out the blocking.

```cpp
// Blinks the green LED until somebody asks it to stop, and then leaves properly.
//   polite_exit          Ctrl-C and kill are events in the loop
//   polite_exit rude     the default: a signal ends the program on the spot
#include <sys/signalfd.h>
#include <sys/timerfd.h>
#include <unistd.h>

#include <csignal>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>

#include "nk/bench.hpp"
#include "nk/error.hpp"
#include "nk/event_loop.hpp"
#include "nk/unique_fd.hpp"

int main(int argc, char** argv) {
  const bool rude = argc > 1 && std::string(argv[1]) == "rude";

  // First thing in main: from here on the kernel keeps these two signals for us.
  sigset_t wanted;
  sigemptyset(&wanted);
  sigaddset(&wanted, SIGINT);    // Ctrl-C
  sigaddset(&wanted, SIGTERM);   // the kill command, and Linux when it shuts down
  if (!rude) {
    errno = ::pthread_sigmask(SIG_BLOCK, &wanted, nullptr);   // returns the error code
    if (errno != 0) nk::throw_errno("pthread_sigmask");
  }
  const nk::UniqueFd signals(::signalfd(-1, &wanted, SFD_NONBLOCK | SFD_CLOEXEC));
  if (!signals) nk::throw_errno("signalfd");

  const nk::Bench bench = nk::open_bench();
  nk::EventLoop loop;
  loop.add(signals.get(), EPOLLIN, [&](std::uint32_t) {
    signalfd_siginfo info{};
    if (::read(signals.get(), &info, sizeof info) < 0) nk::throw_errno("read signalfd");
    const int number = static_cast<int>(info.ssi_signo);
    std::cout << "got signal " << number << " (" << ::strsignal(number) << "), stopping"
              << std::endl;
    loop.stop();
  });

  const nk::UniqueFd timer(::timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC));
  if (!timer) nk::throw_errno("timerfd_create");
  itimerspec setting{};
  setting.it_value.tv_nsec = 1;      // the first time at once
  setting.it_interval.tv_sec = 1;    // then every second
  if (::timerfd_settime(timer.get(), 0, &setting, nullptr) < 0) nk::throw_errno("timerfd_settime");
  loop.add(timer.get(), EPOLLIN, [&](std::uint32_t) {
    std::uint64_t expirations = 0;
    if (::read(timer.get(), &expirations, sizeof expirations) < 0) nk::throw_errno("read timer");
    bench.green->set(!bench.green->get());
  });

  std::cout << "my process number is " << ::getpid() << std::endl;
  loop.run();

  // Everything below runs only if the program is allowed to finish.
  bench.green->set(false);
  std::cout << "green LED off, goodbye" << std::endl;
}
```

- `sigset_t` is a set of signals. You empty it, then add the ones you want.
- `pthread_sigmask` is one of the functions that *return* the error number and leave `errno` alone. We put it into `errno` ourselves, so that `throw_errno` can do its job. Its third argument could receive the old mask. A tidy class would keep that and put it back later. You will write that class in the lab.
- `signalfd(-1, …)`: the `-1` means "make a new descriptor".
- The handler does not switch off the LED. It only says `loop.stop()`. The cleanup stands once, after `loop.run()`, and it is ordinary code that may do anything.
- In the timer, `it_value` is 1 nanosecond: the "at once" from lesson 1.

## Run it

First the rude way. Press Ctrl-C after about two seconds:

```text
pi@sentinel:~/course/code $ ./build/m14/polite_exit rude
my process number is 19395
^C
pi@sentinel:~/course/code $ echo $?
130
```

No goodbye. The exit code is 128 + 2, "ended by signal 2". On the breadboard the green LED may now stay on. What a pin does after its program has gone depends on the kernel version, so never rely on it.

Now the polite way:

```text
pi@sentinel:~/course/code $ ./build/m14/polite_exit
my process number is 19478
^Cgot signal 2 (Interrupt), stopping
green LED off, goodbye
pi@sentinel:~/course/code $ echo $?
0
```

Start it once more, and stop it from a second SSH window with `kill` and the process number:

```text
got signal 15 (Terminated), stopping
green LED off, goodbye
```

Two different callers, one path through your code. (These runs used the simulation, `NK_SIM=1`. It also prints a line such as `[green] ON` for each change of the LED; those lines are left out here.)

## Freezing a program

Ctrl-Z sends `SIGTSTP`. The program is not ended, it is frozen: it keeps its memory, its descriptors and its connections, and does nothing. `fg` ("foreground") wakes it up again.

```text
pi@sentinel:~/course/code $ ./build/m14/polite_exit
my process number is 19632
^Z
[1]+  Stopped                 ./build/m14/polite_exit
pi@sentinel:~/course/code $ fg
./build/m14/polite_exit
```

Only the clock does not wait for it. The monotonic clock goes on, and so does a timerfd. After ten frozen seconds the next `read` of the timer returns about 10.

Remember this. A frozen program is the best stand-in for a crashed peer that you can have on one desk, and you will need one in lesson 4.

> **Pi 4B limit:** The SD card can be damaged if the power goes while Linux is writing. `sudo poweroff` gives every program a `SIGTERM` and some time to finish. Pulling the plug gives none. Shut the Pi down properly whenever you can.

> **On the bench:** Run `polite_exit rude` with the real LED and press Ctrl-C while it is lit. Look whether it stays on. Then do the same without `rude`.

## Check yourself

1. A program creates a signalfd for `SIGINT` but forgets `pthread_sigmask`. What does Ctrl-C do?

<details><summary>Answer</summary>It ends the program, as if there were no signalfd. The default reaction is only suppressed for blocked signals.</details>

2. A program starts a worker thread, and blocks `SIGTERM` afterwards in `main`. Now `kill` arrives. What happens?

<details><summary>Answer</summary>The worker has the old mask, in which SIGTERM is not blocked. The kernel delivers it there, and the whole process ends without cleanup. Block first, then start threads.</details>

3. Can you use a signalfd to survive `kill -9`?

<details><summary>Answer</summary>No. SIGKILL can be neither blocked nor caught. Your device must be able to start again after an abrupt end, too.</details>

## Recap

- By default most signals end the program at once, without destructors and without your cleanup.
- Block the signals at the start of `main`, then read them from a signalfd in the loop.
- The handler only stops the loop. The cleanup follows after `loop.run()`.

Time and signals now arrive in your loop. The next problem is a call that does not fit in there at all: `connect`, which can keep you waiting for more than two minutes.
