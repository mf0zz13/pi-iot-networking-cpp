# Lab: the LED command server

## Goal

Write the server half of your TCP library, `nk/tcp_server.hpp`, and use it for a server that switches the breadboard LEDs on command. You type `led red on` on one computer, and the LED on the Pi lights up.

## What you already have

- The calls and the accept loop from this module's lessons.
- From module 07: `nk::resolve`, `nk::SocketAddress`, `nk::send_all`, `nk::recv_some`, `nk::set_io_timeout`. From module 05: `nk::open_bench`.
- The starter, in `m08-tcp-servers/lab/starter`:

| File | Your part | Given |
|---|---|---|
| `include/nk/tcp_server.hpp` | TODO 1–4 | declarations, `struct Accepted` |
| `led_session.hpp` | TODO 5–6 | `read_line`, `split_words`, `find_led`, `kGoodbye` |
| `led_server.cpp` | TODO 7 | `main` with its arguments and the warning |

`read_line` returns one line without its line ending (`\n` or `\r\n`), or `nullopt` when the client has hung up. It throws if a line is longer than 128 bytes. Module 09 improves on it.

## Requirements

**The header**

1. `tcp_listen(port, bind_address, backlog)` returns a listening TCP socket, bound to that address. The default address is 127.0.0.1. Port 0 lets the kernel choose.
2. It sets `SO_REUSEADDR`, so a server can restart at once. A port that somebody else is listening on is still refused.
3. `tcp_accept(listen_fd)` waits for a client and returns a new descriptor together with the client's address. On `EINTR` and `ECONNABORTED` it tries again.
4. `local_port(fd)` returns the port on our side of a socket.
5. Both kinds of socket are close-on-exec. Every other failure throws `std::system_error` through `throw_errno`.

**The commands.** One line from the client is one command. Every line gets exactly one reply line, ending in `\n`.

| Command | Reply | Effect |
|---|---|---|
| `led COLOUR on`, `led COLOUR off` | `OK COLOUR on`, `OK COLOUR off` | switches red, yellow or green |
| `status` | `OK red=on yellow=off green=off` | none; shows the real states |
| `temp` | `OK 21.0 C` | none; one digit after the point |
| `quit` | `OK bye` | the server hangs up after the reply |

| Mistake | Reply |
|---|---|
| `led` with two more words, but an unknown colour | `ERR no such led` |
| known colour, but not `on` or `off` | `ERR say on or off` |
| `temp`, and reading the sensor throws | `ERR sensor failed` |
| anything else: an empty line, missing or extra words (`led red`), a command in capital letters (`LED red on`) | `ERR unknown command` |

6. Words may be separated by several spaces. `split_words` takes care of that. Colours are in small letters: `Red` is an unknown colour. If both the colour and the last word are wrong, the colour is reported.
7. A mistake changes no LED and does not end the conversation.

**The server**

8. `serve_client(fd, bench, idle)` first sets `idle` as the socket's timeout. It returns when the client hangs up or has been answered `OK bye`. It throws if the client is silent for `idle`, breaks the connection or sends an endless line. It does not catch these errors, and the client gets no `ERR` for them.
9. A last line without a line ending is not carried out. (`read_line` already ensures this.)
10. `serve_forever` serves clients one after the other. A client that makes `serve_client` throw is dropped, and the next one is served.
11. The LEDs keep their state from one client to the next.
12. For each client the server prints one line when it arrives, `PEER connected`, and one when it goes: `PEER finished`, or `PEER dropped: REASON` with the text of the exception. `PEER` is the client's address, such as `127.0.0.1:48902`. These lines are for you. The tests do not read them.

## Suggested path

1. **TODO 1 and 2, `tcp_listen`:** one address is already resolved for you.
2. **TODO 4, `local_port`:** short, and the tests need it early.
3. **TODO 3, `tcp_accept`:** now `test_tcp_server` passes.
4. **TODO 5, `run_command`:** pure text in, text out. No socket is involved.
5. **TODO 6, `serve_client`:** a loop of about four lines. Now `test_led_session` passes.
6. **TODO 7, `serve_forever`:** now `test_led_server` passes.

When you fill in a TODO, delete its `throw` and the `(void)` lines beside it.

## Hints

<details><summary>TODO 1–2: the order of the calls</summary>
socket, setsockopt, bind, listen. Check each of them before you go on. Lesson 3's demo already uses a <code>SocketAddress</code> with bind.
</details>

<details><summary>TODO 3: the peer shows as "(unknown address)"</summary>
<code>peer.length</code> was 0 when you called <code>accept4</code>. It must hold <code>sizeof peer.storage</code>, and it must be set again for each attempt.
</details>

<details><summary>TODO 3: how to try again</summary>
Put everything into <code>while (true)</code>. Return if the descriptor is valid. Otherwise look at <code>errno</code>: for the two harmless values do nothing, so that the loop goes round again. For all others call <code>throw_errno</code>.
</details>

<details><summary>TODO 3: returning a UniqueFd inside a struct</summary>
A <code>UniqueFd</code> cannot be copied, only moved: <code>return {std::move(fd), peer};</code>
</details>

<details><summary>TODO 5: a clear structure</summary>
Split the line first. Then handle one command per <code>if</code>, and test the number of words together with the first word: <code>if (words.size() == 3 &amp;&amp; words[0] == "led")</code>. The last line of the function returns <code>ERR unknown command</code>.
</details>

<details><summary>TODO 5: status and temp</summary>
Every <code>OutputPin</code> from module 03 can tell its state: <code>bench.red->get()</code> is <code>true</code> when the LED is on. For the temperature, build the text with an <code>std::ostringstream</code>, <code>std::fixed</code> and <code>std::setprecision(1)</code>, as in the tutorial's <code>reading_text</code>. That function also prints the name of the metric. Here you start with <code>OK</code> and leave the name out.
</details>

<details><summary>TODO 6: the loop</summary>
<code>while (const std::optional&lt;std::string&gt; line = read_line(fd))</code> runs as long as there is a line. Inside: make the reply, send it with "\n", and return if it was <code>kGoodbye</code>.
</details>

<details><summary>TODO 7: idle is in seconds, serve_client wants milliseconds</summary>
Pass it as it is. <code>std::chrono</code> converts seconds to milliseconds by itself, because nothing can get lost. The other direction would not compile.
</details>

<details><summary>TODO 7: the server dies after a bad client</summary>
The <code>try</code> must be inside the <code>while</code>. <code>tcp_accept</code> stays outside the <code>try</code>.
</details>

## Test it

```text
pi@sentinel:~/course/code $ ./check.sh 08
pi@sentinel:~/course/code $ SAN=1 ./check.sh 08
```

At the start, all 21 checks fail, and each one names a TODO that it is waiting for. At the end:

```text
100% tests passed, 0 tests failed out of 3

Total Test time (real) =   1.88 sec
5/5 passed
9/9 passed
7/7 passed
```

The three lines are the server program, the session and the header. The tests use loopback, free ports and simulated LEDs, so they need no breadboard. If `tcp_accept` or `serve_client` never returns, the test stops after ten seconds and says what to look at.

## On the bench

Build, and start the server with the real LEDs:

```text
pi@sentinel:~/course/code $ cmake -S m08-tcp-servers -B build/m08
pi@sentinel:~/course/code $ cmake --build build/m08 -j2
pi@sentinel:~/course/code $ ./build/m08/lab_led_server 5050
Listening on 127.0.0.1:5050
```

**1. From your laptop, the safe way.** Open a tunnel on the laptop and leave it open: `ssh -L 5050:127.0.0.1:5050 pi@sentinel.local`. In a second laptop window run `nc 127.0.0.1 5050`. Type `led red on`, `status`, `temp`.

**2. From your laptop, directly.** Restart the server with `./build/m08/lab_led_server 5050 0.0.0.0`. Read the warning it prints. On the laptop: `nc PI-ADDRESS 5050`.

> **Safety:** In this mode everybody on your network can switch your LEDs, and all text is readable on the way. Use it only at home, never forward the port in the router, and stop the server afterwards. TLS and authentication come in module 16.

**3. Feel the queue.** Stay connected from the laptop and type nothing. Connect from an SSH window on the Pi and enter `led green on`. Watch the green LED and count. It lights only when the laptop leaves, or when the 30 seconds of idle time are over.

Switch the LEDs off with commands before you press Ctrl-C. If the server says `Device or resource busy`, another program, perhaps `temp_desk`, still holds the pins.

## Stretch goals

- Add `all off`. Decide on the exact reply before you write the code.
- Make the server refuse every command while the button is held.
- Start the server with an idle time of 5 (third argument). Write a shell loop that connects ten silent clients, and measure how long an eleventh one waits.
