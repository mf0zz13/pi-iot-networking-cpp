# Silence

**Where we are.** `recv` waits until something happens: data, the end, or an error (lesson 7). That was comfortable, because the other side always did something sooner or later. This lesson pulls the cable. Then nothing happens any more, and your program has to notice that by itself.

## Waiting for a call back

Somebody has promised to call you back. The phone is silent. Perhaps they have nothing to say yet. Perhaps their phone is broken. From your chair both sound the same. You can't find out by waiting. You can only decide how long you are willing to wait.

The same is true for your Pi. If a program ends, its kernel says goodbye. If somebody pulls the cable or the plug, nobody is left to say anything. We tried it in the practice network. The Pi waited in `recv` for the laptop, and we cut the laptop's cable. 60 seconds later the Pi's list of connections said:

```text
$ ss -tn
State Recv-Q Send-Q Local Address:Port  Peer Address:Port
ESTAB 0      0      192.168.1.50:58042 192.168.1.23:9000
```

`ESTAB` means "established": all is well, as far as the Pi knows. It would say so tomorrow, too. `recv` has no reason to return, and so it waits for ever.

> **Key term — timeout:** a limit for how long a call may wait. When the time is over, the call returns with an error, although nothing has gone wrong here.

## How it works, exactly

A socket has options, and `setsockopt()` changes them. Two of them limit the waiting:

| Option | Limits |
|---|---|
| `SO_RCVTIMEO` | how long one `recv` waits for the first byte |
| `SO_SNDTIMEO` | how long one `send` waits for room (lesson 10) |

The time goes into a `timeval`, an old struct with two numbers: whole seconds, and the rest in **micro**seconds.

| You want | `tv_sec` | `tv_usec` |
|---|---|---|
| 2 seconds | 2 | 0 |
| 1500 ms | 1 | 500000 |
| 250 ms | 0 | 250000 |
| no limit | 0 | 0 |

The two fields have types of their own, `time_t` for the seconds and `suseconds_t` for the microseconds. Both are whole numbers with a sign. In the lab you will see a `static_cast` to them. It only says that the conversion is meant.

The second number has to stay below one million. If it doesn't, `setsockopt` refuses, with "Numerical argument out of domain", and changes nothing. The old limit stays. On a new socket that is no limit at all.

You set the option once. From then on it holds for each call by itself, so every `recv` gets the full time again.

When the time is over, `recv` returns -1, and `errno` is `EAGAIN`. You know that number from the full pipe in module 03. Its text is "Resource temporarily unavailable". Read it as "nothing here right now". (Other programs often write `EWOULDBLOCK`. On Linux that is the same number.) **The connection is still in order.** You may ask again, and nothing that arrives later is lost.

## See it in C++

`demos/patience.cpp` listens with a time limit, and gives up after three silences in a row:

```cpp
// Waits for data, but not for ever.
//   patience IP PORT TIMEOUT_MS          for example: patience 127.0.0.1 9000 1500
#include <sys/socket.h>
#include <sys/time.h>  // timeval

#include <cerrno>
#include <chrono>
#include <exception>
#include <iostream>

#include "call.hpp"
#include "nk/bytes.hpp"

using Clock = std::chrono::steady_clock;

void limit_waiting(int fd, std::chrono::milliseconds limit) {
  timeval tv{};
  tv.tv_sec = limit.count() / 1000;           // whole seconds
  tv.tv_usec = limit.count() % 1000 * 1000;   // the rest, in MICROseconds
  if (::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv) != 0) nk::throw_errno("SO_RCVTIMEO");
}

void listen_until_bored(int fd) {
  nk::Bytes buffer(1024);
  int silences = 0;
  while (silences < 3) {
    const auto start = Clock::now();
    const ssize_t received = ::recv(fd, buffer.data(), buffer.size(), 0);
    const int error = errno;   // save it: the clock and std::cout may change it
    const auto waited = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start);
    std::cout << "after " << waited.count() << " ms: ";

    if (received > 0) {
      std::cout << received << " bytes" << std::endl;
      silences = 0;
    } else if (received == 0) {
      std::cout << "the other side has finished" << std::endl;
      return;
    } else if (error == EAGAIN) {
      std::cout << "nothing" << std::endl;
      ++silences;
    } else {
      errno = error;
      nk::throw_errno("recv");
    }
  }
  std::cout << "three silences in a row: giving up\n";
}

int main(int argc, char** argv) {
  if (argc != 4) {
    std::cerr << "usage: patience IP PORT TIMEOUT_MS\n";
    return 2;
  }
  try {
    const nk::UniqueFd fd = call(argv[1], argv[2]);
    limit_waiting(fd.get(), std::chrono::milliseconds(parse_number(argv[3], 1, 60'000)));
    listen_until_bored(fd.get());
  } catch (const std::exception& problem) {
    std::cerr << "patience: " << problem.what() << "\n";
    return 1;
  }
}
```

- `limit.count() % 1000 * 1000`: the remainder gives the milliseconds that don't fill a second, and times 1000 they become microseconds.
- `const int error = errno;` stands directly behind `recv`. The clock and `std::cout` come next, and both may change `errno`.
- Data sets `silences` back to 0. "Three silences in a row" is *our* rule. TCP has no opinion on it.
- 0 and `EAGAIN` are two branches. The end of a conversation is no silence, and a silence is no end.

## Run it

Window A: `nc -l 9000`. Window B:

```text
$ ./build/m07/patience 127.0.0.1 9000 1500
```

Wait for two seconds, type `hello` in window A, a second later `again`, and then nothing more:

```text
after 1527 ms: nothing
after 471 ms: 6 bytes
after 1005 ms: 6 bytes
after 1531 ms: nothing
after 1503 ms: nothing
after 1504 ms: nothing
three silences in a row: giving up
```

`hello` came *after* a timeout, and it arrived in good order. A timeout harms nothing.

And look at the numbers. We asked for 1500 ms and got up to 31 more. The kernel promises "not shorter". It never promises "exactly".

> **Pi 4B limit:** Linux on the Pi is not a real-time system (module 03). When the time is over, another program may have the processor, and yours has to wait a little longer. So use a timeout for "give up after about two seconds", and never for a pulse of an exact length on a pin.

## How long is long enough?

There is no right number. There is only a trade:

| Limit | Good | Bad |
|---|---|---|
| short, 200 ms | you react quickly | you give up on slow but healthy connections |
| long, 60 s | bad Wi-Fi is no problem | the device looks frozen for a minute |

At home an answer takes a few milliseconds, and across an ocean perhaps 200. For a question that should be answered at once, a few seconds are a good start. If a *person* has to type the answer, take more.

A limit doesn't tell you *why* it is silent. It only gives your program its turn again.

```visual
file: two-silences.html
caption: Compare the two lower boxes. When do they differ for the first time?
text: Two conversations stand side by side. In both of them the Pi waits in recv, and nobody types on the laptop. Fields show what the Pi knows: the result of recv, what ss says about the connection, and the silences in a row. A bar shows the waiting time. You choose between no limit and a limit of 1500 ms.
  Step 1, the same with both choices: on the right somebody pulls the cable. On the Pi's side nothing changes: recv waits, and ss says ESTAB, exactly as on the left.
  No limit, step 2: 60 seconds later both sides still show the same.
  Step 3: on the left somebody types hello, and recv returns 6 bytes. On the right nothing will ever come, and recv waits for ever.
  Limit of 1500 ms, step 2: the time is over. Both sides get -1 and EAGAIN, one silence each, and ss still says ESTAB.
  Step 3: both have asked again. On the left hello comes before the limit, 6 bytes, and the count of silences goes back to 0. On the right it is EAGAIN again, the second silence.
  Step 4: on the left there is one silence after hello. On the right it is the third in a row, and the program gives up.
  Until step 2 the two sides are equal in every field, although one has a cable and the other has none. The limit doesn't tell them apart, but it ends the wait. The picture is a simulation.
```

## What this limit doesn't cover

`SO_RCVTIMEO` is not for `connect`. We set it to two seconds and called into silence, and `connect` gave up after 134 seconds, exactly as it did without it. (Linux applies the *other* option to it, `SO_SNDTIMEO`, if you set it before the call. Then `connect` fails with "Operation now in progress". That is a story of its own, and module 14 tells it.)

> **Common mistake:** Setting no limit, because it works. It does, on your desk, where nobody pulls cables. A device that waits for ever doesn't crash, and it writes no error into any log. It only stops doing its job, and nobody notices until somebody asks.

> **On the bench:** A device without a screen has to show that it is waiting. In this course, yellow means "calling or waiting". A yellow LED that never goes out is a missing timeout that you can see from the door. Try the real thing today without any LED: run `nc -l 9000` on your laptop (on Windows `ncat -l 9000`), and `./build/m07/patience LAPTOP-ADDRESS 9000 5000` on the Pi. Then cut the laptop off: pull its cable, or switch off its Wi-Fi, whichever it uses.
>
> Look before you cut. If you sit at this laptop with SSH, your windows freeze with it. Then let the Pi take notes, as in module 06, lesson 2:
>
> `notes=$(mktemp ~/patience-XXXXXX); echo "$notes"`
>
> `./build/m07/patience LAPTOP-ADDRESS 9000 5000 > "$notes" &`
>
> Cut the connection at once, wait 20 seconds, and connect the laptop again. Then `cat "$notes"`. If you had to log in again, use the name that you wrote down, and type `cd ~/course/code` before you go on.
>
> If you'd rather not touch the network, pause `nc` instead. Do that in two SSH windows, because Windows has no Ctrl-Z like this. In window A start `nc -l 9000`, and press Ctrl-Z. In window B run `./build/m07/patience 127.0.0.1 9000 5000`. It hears the same silence. When it has given up, type `fg` in window A. `nc` wakes up, finds that the call is over, and ends.
>
> What does `patience` print, and what would `chunks` do in its place?

## Check yourself

1. Somebody pulls the plug of the other machine. Your `recv` has no limit. What does it return, and when?

<details><summary>Answer</summary>Nothing, and never. No packet arrives that could tell your kernel about it.</details>

2. You want 250 ms and write `tv_usec = 250`. What do you get?

<details><summary>Answer</summary>A quarter of a millisecond. The field counts microseconds. The kernel rounds that up a little, but your program gives up almost at once.</details>

3. `recv` returned -1 with `EAGAIN`. Do you have to connect again?

<details><summary>Answer</summary>No. Only this one wait is over. The connection is in order as far as anybody knows, and whether you go on is your decision.</details>

## Recap

- A peer that has lost its power is silent, and without a limit `recv` waits for ever.
- `SO_RCVTIMEO` limits each `recv`. The rest behind the seconds goes in as microseconds.
- `EAGAIN` means "nothing yet". It is neither the end nor a broken connection.

There is one more way out of a wait, and it has nothing to do with the network. Press Ctrl-Z while `patience` waits, then type `fg`, and see what happens.
