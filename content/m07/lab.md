# Lab: nk/address.hpp and nk/tcp.hpp

## Goal

You write two headers of your `netkit` library: one for addresses, one for the client side of TCP. Every networked program from here to the finished device uses them.

## What you already have

In `m07-tcp-clients/lab/starter/`:

| File | State |
|---|---|
| `include/nk/address.hpp` | declarations and comments are finished, TODO 1 to 4 are yours |
| `include/nk/tcp.hpp` | the same, TODO 5 to 8 are yours |
| `ask.cpp` | finished. A small program that uses your headers on the breadboard |

Three things are given:

- `detail::connect_socket(fd, address)` in `tcp.hpp` calls `connect` and also copes with a signal in the middle, in the way lesson 4 describes (`poll`, then `SO_ERROR`). It returns 0, or the `errno` value of the failure.
- The line with `std::unique_ptr<addrinfo, …>` in `resolve`. It is a `unique_ptr` that calls `freeaddrinfo` instead of `delete`, so the list is freed on every way out.
- The check for an empty buffer in `recv_some`. A `recv` with room for 0 bytes returns 0, which would look like "the peer has finished". So the function throws `std::invalid_argument` before it calls `recv`.

`ByteView`, `as_bytes` and `to_text` come from your `bytes.hpp` (module 04), and `open_bench()` from module 05.

## Requirements

**`nk/address.hpp`**

1. `SocketAddress::port()` returns the port as a normal number, for `AF_INET` and `AF_INET6`. For any other family, also for an empty `SocketAddress`, it returns 0.
2. `SocketAddress::to_string()` returns `192.168.1.20:5000` for IPv4 and `[2001:db8::7]:443` for IPv6. It never asks for a name. If `getnameinfo` fails, as it does for an empty `SocketAddress`, the result is `(unknown address)`.
3. `resolve(host, port, socktype)` asks `getaddrinfo` for both families, with the given `socktype` and `AI_NUMERICSERV`. If the lookup fails, it throws a `std::runtime_error` with the message `resolve HOST: REASON`, with the reason from `gai_strerror`. For `EAI_SYSTEM` it uses `throw_errno("resolve " + host)`.
4. `resolve` returns every address of the list, in the same order. Each `SocketAddress` holds a copy of the bytes in `storage` and the size in `length`.

**`nk/tcp.hpp`**

5. `tcp_connect(host, port)` tries the addresses from `resolve` in order and returns the first socket that connects.
   - Each socket has the family of its address and is created with `SOCK_CLOEXEC`.
   - Failed attempts leave no descriptor open.
   - If no address works, it throws a `std::system_error` with the `errno` value of the **last** attempt and the text `connect to HOST:PORT`. Keep that value in a variable of your own (lesson 2, the line about `return errno;`). The tests let a successful `close()` change `errno`, which it is allowed to do.
6. `set_io_timeout(fd, timeout)` sets `SO_RCVTIMEO` **and** `SO_SNDTIMEO`. 1500 ms means 1 second and 500,000 microseconds. 0 ms switches the timeouts off. If `setsockopt` fails, it throws with `throw_errno`.
7. `send_all(fd, data)` returns when the kernel has accepted every byte.
   - It continues after a partial send and repeats the call after `EINTR`.
   - Empty data means no `send` at all.
   - Any other error, including `EAGAIN` from a timeout, is thrown with `throw_errno("send")`.
   - A peer that has left leads to `EPIPE`, never to `SIGPIPE`.
8. `recv_some(fd, buffer)` makes one successful `recv` and returns its count, even if the buffer is not full. 0 means that the peer has finished. It repeats the call after `EINTR`. Any other error, including `EAGAIN`, is thrown with `throw_errno("recv")`.

## Suggested path

Go in the order of the numbers, and test after every TODO. The name of each test starts with the TODO it belongs to. After TODO 4, `test_address` passes completely.

| Step | Lesson to look at |
|---|---|
| TODO 1, 2 | lesson 2, "Keeping an address"; `describe` in `lookup.cpp` |
| TODO 3, 4 | lesson 2, the table of `addrinfo` fields and `main` in `lookup.cpp` |
| TODO 5 | lesson 2, `try_address` |
| TODO 6 | lesson 4, `limit_waiting` |
| TODO 7 | lesson 5, `big_send.cpp` and the table of errors |
| TODO 8 | lesson 4, the four results of `recv` |

## Hints

<details><summary>TODO 2: which arguments does getnameinfo want?</summary>

`data()` and `length`, then your char array (`NI_MAXHOST` bytes) and its size, then `nullptr, 0` because the port as text is not needed, then `NI_NUMERICHOST`. It returns 0 on success.
</details>

<details><summary>TODO 3: the port must be text</summary>

`getaddrinfo` takes two C strings: `host.c_str()` and `std::to_string(port).c_str()`.
</details>

<details><summary>TODO 5: the shape of the loop</summary>

Start with `int last_error = 0;`. In the loop there are two places where something can fail: `socket()` (then `errno` holds the reason) and `connect_socket()` (then the return value is the reason). Both store into `last_error` and go on with the next address.
</details>

<details><summary>TODO 5: how to throw the right error at the end</summary>

`throw_errno` reads `errno`. So assign first: `errno = last_error;`, and call it on the next line.
</details>

<details><summary>TODO 7: how to move forward</summary>

`data` is your own copy of the view. `data = data.subspan(n)` drops the first `n` bytes. The loop condition is `!data.empty()`.
</details>

<details><summary>TODO 8: it hangs</summary>

You are probably collecting until the buffer is full. The word "some" in the name is meant seriously. One `recv` that succeeds is enough. The loop is only there for `EINTR`.
</details>

## Test it

```text
pi@sentinel:~/course/code $ ./check.sh 07
```

There are two test programs. `test_address` has 10 checks for TODO 1 to 4, `test_tcp` has 22 for TODO 5 to 8. At the start they report `0/10 passed` and `1/22 passed`; the one that passes is the empty-buffer check that you were given. Every failure names its TODO:

```text
  FAIL  TODO 1: port() of an IPv4 address (34835 instead of 5000 means: byte order)
        unexpected exception: TODO 1: SocketAddress::port
```

At the end:

```text
100% tests passed, 0 tests failed out of 2

Total Test time (real) =   0.85 sec
10/10 passed
22/22 passed
```

The tests need no network. They contain a small server, and versions of `send` and `recv` that can have a bad day: accept only 1000 bytes, or report `EINTR` three times. If a call of yours never returns, the test stops after ten seconds and says what to look at.

Then run it with the memory checkers on: `SAN=1 ./check.sh 07`.

## On the bench

`check.sh` has also built `lab_ask`, in a folder of its own under `~/course/code/build`. (If you set the variable `BUILD_ROOT`, look there instead of in `build`.) It connects, sends a question, and prints what comes back. Yellow means connecting or waiting, green means data has arrived, red means trouble.

On the laptop, run `nc -l 5050`. On the Pi, with your laptop's address:

```text
pi@sentinel:~/course/code $ build/m07-tcp-clients-starter-OFF/lab_ask 192.168.1.20 5050 "how warm is it?"
```

Type an answer on the laptop within ten seconds, then press Ctrl-C there. Try it again and don't answer: after ten seconds `recv_some` gives up and red comes on.

Now leave your home network. NIST, the American standards institute, runs public time servers with a very simple protocol: you connect, you get one line, the server closes.

```text
pi@sentinel:~/course/code $ build/m07-tcp-clients-starter-OFF/lab_ask time.nist.gov 13
```

Expected on the Pi: one line with a day number, the date as year-month-day, the time in UTC, some status numbers, and `UTC(NIST) *`. Compare it with `date -u`. Wait at least four seconds between two calls; that is the server's rule. If nothing answers, your provider may block the port, and the lab is still complete.

## Stretch goals

1. Extend `ask.cpp`: let the program wait until the button is pressed, and only then connect.
2. Print which address the connection really uses. `getpeername(fd, …)` fills a `sockaddr_storage`, and your `to_string` does the rest. See `man getpeername`.
3. Write `recv_exactly(fd, buffer)`, which fills the whole buffer, or throws if the peer finishes too early.
