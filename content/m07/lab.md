# Lab: `nk/address.hpp` and `nk/tcp.hpp`

## Goal

Write two headers for your library: one for addresses, and one for the client side of TCP. They put the traps of this module in one place, so that no later program has to think of them. Everything that talks over TCP from here to the finished device uses them. The tests need no network.

## What you already have

- The programs of lessons 2 to 5 for the addresses, and those of lessons 8 to 11 for the rest. `call.hpp` and `tempsend.cpp` do most of this already, but only for IPv4.
- `ByteView`, `as_bytes` and `to_text` from module 04, `open_bench()` from module 05.
- The starter, in `m07-tcp-clients/lab/starter`:

| File | What to do |
|---|---|
| `include/nk/address.hpp` | TODO 1 to 4 |
| `include/nk/tcp.hpp` | TODO 5 to 8 |
| `ask.cpp` | nothing; it works as soon as your headers do |

These parts of the headers are done:

| Given | What it does |
|---|---|
| `struct SocketAddress` | the storage and the length from lesson 4, always together. `data()` gives the pointer that `connect` wants, and `family()` the family |
| the line with `std::unique_ptr<addrinfo, …>` in `resolve` | a `unique_ptr` that calls `freeaddrinfo` in place of `delete`. So the list is given back on every way out |
| `detail::connect_socket(fd, address)` | calls `connect`, and finishes the call if a signal interrupts it (lesson 9). It returns 0, or the `errno` value of the failure |
| the first line of `recv_some` | refuses an empty buffer with `std::invalid_argument`, because `recv` would return 0 for it, and that would look like the end |

All commands start in `~/course/code`:

```text
pi@sentinel:~ $ cd ~/course/code
pi@sentinel:~/course/code $ nano m07-tcp-clients/lab/starter/include/nk/address.hpp
```

Please leave `address.hpp` and `tcp.hpp` in `netkit/include/nk` closed until you are finished. They are the solution.

## Requirements

**The address**

1. **`SocketAddress::port()`** returns the port as an ordinary number, for `AF_INET` and for `AF_INET6`. For any other family it returns 0, and so also for an empty `SocketAddress`.
2. **`SocketAddress::to_string()`** returns `192.168.1.23:9000` for IPv4 and `[2001:db8::7]:443` for IPv6. It writes numbers, and never looks up a name. If `getnameinfo` fails, as it does for an empty `SocketAddress`, the result is `(unknown address)`.
3. **`resolve(host, port, socktype)`** asks `getaddrinfo` for both families, for the given `socktype`, and with the flag `AI_NUMERICSERV`.
   - If the code is `EAI_SYSTEM`, it throws with `throw_errno`. The text is `resolve HOST`.
   - For any other code it throws a `std::runtime_error` with the text `resolve HOST: REASON`. The reason comes from `gai_strerror`.
   - `resolve` looks up a **host**, as in lesson 3. It takes every spelling that `getaddrinfo` takes, also `127.1`. Don't add a check of your own.
4. It returns **every** address of the list, in the same order. Each `SocketAddress` has its own copy of the bytes, and the right `length`. (A lookup that succeeds gives at least one address. You needn't provide for an empty list.)

**The conversation**

5. **`tcp_connect(host, port)`** calls the addresses from `resolve` in their order, and returns the first socket that gets through.
   - Each address gets a new socket, of the family of that address, with `SOCK_CLOEXEC`.
   - If `socket()` fails, that is a failed attempt, and the next address is tried.
   - A failed attempt leaves no descriptor open.
   - If no address works, it throws a `std::system_error`, with the `errno` value of the **last** attempt and the text `connect to HOST:PORT`. In the tests, `close()` changes `errno` also when it succeeds. It is allowed to.
6. **`set_io_timeout(fd, timeout)`** sets the limit for both directions, `SO_RCVTIMEO` and `SO_SNDTIMEO`. 1500 ms are 1 second and 500,000 microseconds. 0 ms switches the limits off. If `setsockopt` fails, it throws with `throw_errno`.
7. **`send_all(fd, data)`** returns when the kernel has taken every byte.
   - After a partial send it goes on with the rest. After `EINTR` it calls again.
   - If `data` is empty, it doesn't call `send` at all.
   - Any other error is thrown, with `throw_errno("send")`. That includes `EAGAIN`: whoever has set a limit wants to be released.
   - If the peer is gone, you get an ordinary error, and never the signal `SIGPIPE`. Throw whatever `errno` says, `EPIPE` or `ECONNRESET` (lesson 11). How many sends succeed before that is not your concern. In the test the peer has read everything and closed, and there it ends with `send: Broken pipe`.
8. **`recv_some(fd, buffer)`** returns what **one** successful `recv` brings, also if the buffer isn't full. 0 means that the peer has finished. After `EINTR` it calls again. Any other error is thrown, with `throw_errno("recv")`, and that includes `EAGAIN`.

## Suggested path

Follow the numbers, and run `./check.sh 07` after each one. There are two test programs, `test_address` for TODO 1 to 4 and `test_tcp` for TODO 5 to 8.

| After | Function | Look at | `test_address` | `test_tcp` |
|---|---|---|---|---|
| the start | – | – | 0/11 | 1/25 |
| TODO 1 | `port` | lesson 4 | 2/11 | 1/25 |
| TODO 2 | `to_string` | lessons 3 and 4 | 5/11 | 1/25 |
| TODO 3 | `resolve`, the question | lesson 3 | 7/11 | 1/25 |
| TODO 4 | `resolve`, the copies | lesson 4 | 11/11 | 1/25 |
| TODO 5 | `tcp_connect` | lesson 5 | 11/11 | 10/25 |
| TODO 6 | `set_io_timeout` | lesson 8 | 11/11 | 13/25 |
| TODO 7 | `send_all` | lessons 9 to 11 | 11/11 | 20/25 |
| TODO 8 | `recv_some` | lessons 6 to 9 | 11/11 | 25/25 |

The one test of `test_tcp` that passes from the start is the empty buffer, which was given to you.

When you fill in a function, delete its `throw`, and the `(void)` lines if there are any. If `check.sh` ends with `BUILD FAILED`, no test has run yet. Read the first error: it names a file and a line.

## Hints

<details><summary>TODO 1: how do I look at the storage as a sockaddr_in?</summary>
<code>reinterpret_cast&lt;const sockaddr_in*&gt;(&amp;storage)</code> gives a pointer to it. Then <code>-&gt;sin_port</code>, and turn the bytes round. The function in <code>keep_address.cpp</code> does it.
</details>

<details><summary>TODO 2: what does getnameinfo want?</summary>
<code>data()</code> and <code>length</code>, then your <code>char</code> array of <code>NI_MAXHOST</code> bytes and its size. Then <code>nullptr, 0</code>, because we write the port ourselves, and at the end <code>NI_NUMERICHOST</code>. It returns 0 if all went well.
</details>

<details><summary>TODO 3: getaddrinfo doesn't take my port</summary>
It wants text: <code>host.c_str()</code> and <code>std::to_string(port).c_str()</code>.
</details>

<details><summary>TODO 4: IPv4 works, and IPv6 loses its end</summary>
How many bytes do you copy? The size stands in the list, beside the pointer. It isn't <code>sizeof(sockaddr)</code>.
</details>

<details><summary>TODO 5: the shape of the loop</summary>
Begin with <code>int last_error = 0;</code>. In the loop two things can fail. For <code>socket()</code> the reason is in <code>errno</code>. For <code>connect_socket()</code> it is the return value. Both go into <code>last_error</code>, and then comes the next address. If it worked, <code>return fd;</code>.
</details>

<details><summary>TODO 5: how do I throw the right error at the end?</summary>
<code>throw_errno</code> reads <code>errno</code>. So make the text first, then write <code>errno = last_error;</code>, and call it in the line after that.
</details>

<details><summary>TODO 7: how do I move on after a partial send?</summary>
<code>data</code> is your own copy of the view. <code>data = data.subspan(n)</code> drops the first <code>n</code> bytes. The loop goes on while <code>data</code> isn't empty.
</details>

<details><summary>TODO 8: it hangs</summary>
You are probably collecting until the buffer is full. Take the word "some" in the name seriously. One <code>recv</code> that succeeds is enough, and the loop is there for <code>EINTR</code> only.
</details>

## Test it

```text
pi@sentinel:~/course/code $ ./check.sh 07
pi@sentinel:~/course/code $ SAN=1 ./check.sh 07
```

At the start each failure names the TODO that it waits for:

```text
  FAIL  TODO 1: port() of an IPv4 address (10275 instead of 9000 means: byte order)
        unexpected exception: TODO 1: SocketAddress::port
```

Later it says what your code did:

```text
  FAIL  TODO 7: the kernel accepts only 1000 bytes per send: everything still arrives
        the peer got 1000 bytes, but you sent 20500
```

How can a test make the kernel take only 1000 bytes? The test program has its own `send`, `recv`, `socket`, `close` and `getaddrinfo`, and your header ends up calling those. They pass everything on to the real ones. But they can have a bad day.

If `tcp_connect`, `send_all` or `recv_some` never returns, the test ends after ten seconds and says what to look at. The other functions have no such guard, because nothing in them waits for a peer. If one of them hangs all the same, `check.sh` stops the whole test program after 60 seconds, or up to 180 with `SAN=1`.

The lab is finished when both commands end with `11/11 passed` and `25/25 passed`.

## On the bench

`ask.cpp` is a small client that uses your headers. It connects, sends a question, and prints the answer until the other side has finished. Yellow means calling or waiting, green means that something has arrived, and red means trouble. `check.sh` builds in a folder of its own, so bring `build/m07` up to date first:

```text
pi@sentinel:~/course/code $ cmake --build build/m07 -j2
```

On the laptop, run `nc -l 9000` (on Windows `ncat -l 9000`). On the Pi, with your `LAPTOP-ADDRESS`:

```text
$ ./build/m07/lab_ask 192.168.1.23 9000 "how warm is it?"
connected to 192.168.1.23
21 degrees
the other side has finished
```

Type the answer on the laptop within ten seconds, and then press Ctrl-C there. Two seconds later all LEDs are off again.

Do it once more, and don't answer. `nc` has ended with your Ctrl-C, so start `nc -l 9000` again first. After ten seconds `recv_some` gives up, red comes on for two seconds, and you read `recv: Resource temporarily unavailable`.

Now leave the house. `example.com` is a web server for examples. In module 15 you learn its language. For today it is enough that it answers this question, and then hangs up:

```text
$ ./build/m07/lab_ask example.com 80 $'GET / HTTP/1.0\r\nHost: example.com\r\n\r'
connected to example.com
HTTP/1.1 200 OK
...
```

(The `$'…'` makes the shell turn `\r` and `\n` into the real characters.) A name, several addresses, a stream of unknown length, and an end: your two headers have spoken to the internet. `ask.cpp` shows only plain characters and puts a dot for every other byte. What a stranger sends could otherwise be a command for your terminal. Once or twice is enough; the server isn't there for load tests.

> **Pi 4B limit:** The time limits are in the hands of the caller, and there is no number in `tcp.hpp`. `ask.cpp` takes ten seconds, because a person has to type the answer. A device on weak Wi-Fi needs another number than one on a cable, and a library can't know that.

## Stretch goals

- Let `ask.cpp` wait until the button on the breadboard is pressed, and only then call.
- Print the address that the connection really uses. `getpeername(fd, …)` fills in a `sockaddr_storage` and a length, and your `to_string` does the rest. See `man getpeername`.
- Write `recv_exactly(fd, buffer)`. It fills the whole buffer, or throws if the peer finishes too early. Why can such a function hang if you ask for one byte too many?
