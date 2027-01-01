# Lab: the LED command server

## Goal

Write the server half of your TCP library, `nk/tcp_server.hpp`. Then use it for a server that switches the breadboard's LEDs on command. You type `led red on` on your laptop, and the red LED on the Pi lights up. The tests need no breadboard and no network.

## What you already have

- The programs of the lessons. Lessons 1, 5 and 9 are for `tcp_listen`, lesson 2 for `local_port`, lessons 4 and 7 for `tcp_accept` and the server's loop, lesson 11 for the time limit.
- From module 07: `resolve`, `SocketAddress`, `send_all`, `recv_some`, `set_io_timeout`. From module 05: `open_bench`.
- The starter, in `m08-tcp-servers/lab/starter`:

| File | Your part | Given |
|---|---|---|
| `include/nk/tcp_server.hpp` | TODO 1 to 4 | the declarations, `struct Accepted`, the line with `resolve` |
| `led_session.hpp` | TODO 5 and 6 | `read_line`, `split_words`, `find_led`, `kGoodbye` |
| `led_server.cpp` | TODO 7 | `main`, with its arguments and its warning |

`read_line(fd)` returns the next line without its ending (`\n` or `\r\n`), or `nullopt` when the client has hung up. It throws a `ParseError` if more than 128 bytes stand before the `\n`, and passes on the errors of `recv_some`. A `\r` at the end is one of the 128, although you don't get to see it. Module 09 builds something better.

All commands start in `~/course/code`. Please leave `netkit/include/nk/tcp_server.hpp` closed until you are finished. It is the solution.

## Requirements

**The header**

1. **`tcp_listen(port, bind_address, backlog)`** returns a listening TCP socket at this address. Without a second argument that is 127.0.0.1. Port 0 lets the kernel choose. `listen` gets the `backlog` that the caller has asked for.
   - The socket has the family of the address, and `SOCK_CLOEXEC`.
   - `SO_REUSEADDR` is set, so that a server can restart at once. An address and port at which somebody is listening are still refused.
   - Each of the four calls can fail, and then you throw a `std::system_error`, through `throw_errno`. The texts are `socket`, `SO_REUSEADDR`, `bind ADDRESS:PORT` and `listen`. `ADDRESS:PORT` is what `to_string()` returns. (An address that `resolve` can't read has failed before that, in the given line. Its exceptions from module 07 pass through, and you have nothing to do.)
   - The error keeps the `errno` value of the call that has failed. In one test, `getnameinfo`, which `to_string()` uses, changes `errno` also when it succeeds. It is allowed to.
   - A failed call leaves no descriptor open.
2. **`tcp_accept(listen_fd)`** waits for the next client. It returns a new descriptor with `SOCK_CLOEXEC`, together with the client's address.
   - After `EINTR` and `ECONNABORTED` it tries again. The address has to be right then, too, so set the length before every attempt. The test is stricter here than Linux, which leaves the length alone when `accept4` fails: in the test there is a 0 in it afterwards.
   - Any other error is thrown at once, with `throw_errno("accept")`.
3. **`local_port(fd)`** returns the port on our side of a socket, as an ordinary number. If `getsockname` fails, it throws with `throw_errno("getsockname")`.

**The commands: `run_command(line, bench)`.** One line from the client is one command, and it gets one reply. The function returns the reply without a line ending.

| Command | Reply | Effect |
|---|---|---|
| `led COLOUR on`, `led COLOUR off` | `OK COLOUR on`, `OK COLOUR off` | switches red, yellow or green |
| `status` | `OK red=on yellow=off green=off` | none. It shows the real state of the pins |
| `temp` | `OK 21.0 C` | none. One digit after the point |
| `quit` | `OK bye` (that is `kGoodbye`) | `serve_client` ends the conversation |

| Mistake | Reply |
|---|---|
| `led` with two more words, and the colour is unknown | `ERR no such led` |
| the colour is known, but the last word is neither `on` nor `off` | `ERR say on or off` |
| `temp`, and reading the sensor throws | `ERR sensor failed` |
| anything else: an empty line, a word too many or too few (`led red`, `quit now`), capital letters (`LED red on`) | `ERR unknown command` |

4. There may be several spaces between the words. `split_words` takes care of that. Colours have small letters: `Red` is an unknown colour. If the colour *and* the last word are wrong, the reply is about the colour.
5. A mistake changes no LED, and it doesn't end the conversation.

**The conversation: `serve_client(fd, bench, idle)`**

6. First it sets `idle` as the time limit of the socket. Then every line gets exactly one reply, with `\n` at its end.
7. It returns when the client has hung up, or right after `OK bye` has been sent. It answers nothing that comes after `quit`.
8. It throws when the client is silent for `idle`, breaks the connection, or sends a line that is too long. It catches none of these errors, and the client gets no `ERR` for them.
9. A last line without a line ending is not carried out. (`read_line` sees to that already.)

**The server: `serve_forever(listener, bench, idle)`**

10. It serves one client after the other, for ever. If `serve_client` throws anything derived from `std::exception`, this client is dropped, and the next one is served.
11. If `tcp_accept` throws, the exception leaves `serve_forever`.
12. For each client it prints one line at the beginning, `PEER connected`, and one at the end: `PEER finished`, or `PEER dropped: REASON` with the text of the exception. `PEER` is the client's address, such as `127.0.0.1:48902`. These lines are for you. The tests don't read them.

The LEDs keep their state from one client to the next. You get that for free, because there is only one `bench`.

## Suggested path

Run `./check.sh 08` after each step. There are three test programs:

| After | Function | Look at | `test_tcp_server` | `test_led_session` | `test_led_server` |
|---|---|---|---|---|---|
| the start | – | – | 0/15 | 0/9 | 0/6 |
| TODO 1 and 2 | `tcp_listen` | lessons 1, 5 and 9 | 8/15 | 0/9 | 0/6 |
| TODO 4 | `local_port` | lesson 2 | 10/15 | 0/9 | 0/6 |
| TODO 3 | `tcp_accept` | lessons 4 and 7 | 15/15 | 0/9 | 0/6 |
| TODO 5 | `run_command` | the tables above | 15/15 | 4/9 | 0/6 |
| TODO 6 | `serve_client` | lesson 11 | 15/15 | 9/9 | 0/6 |
| TODO 7 | `serve_forever` | lesson 7 | 15/15 | 9/9 | 6/6 |

TODO 4 comes before TODO 3, because it is the shorter one of the same kind. For TODO 5 you need no sockets at all: text goes in, and text comes out.

When you fill in a function, delete its `throw`, and the `(void)` lines beside it. If `check.sh` ends with `BUILD FAILED`, no test has run yet. Read the first error: it names a file and a line.

## Hints

<details><summary>TODO 1 and 2: the order of the calls</summary>
<code>socket</code>, <code>setsockopt</code>, <code>bind</code>, <code>listen</code>, and a check after each of them. <code>open_at</code> in <code>who_can_knock.cpp</code> already works with a <code>SocketAddress</code>.
</details>

<details><summary>TODO 2: "Inappropriate ioctl for device"?</summary>
You make the text after the failure. <code>address.to_string()</code> changes <code>errno</code> in this test, and <code>throw_errno</code> reads it only afterwards. Put the finished text into a <code>const std::string</code> before you call <code>bind</code>.
</details>

<details><summary>TODO 3: the client's address is "(unknown address)"</summary>
<code>peer.length</code> was 0 when you called <code>accept4</code>. It has to be <code>sizeof peer.storage</code>, and that before <em>every</em> attempt. The easiest way is to make <code>peer</code> inside the loop.
</details>

<details><summary>TODO 3: how do I try again?</summary>
Put everything into <code>while (true)</code>. If the descriptor is valid, return. Otherwise look at <code>errno</code>: for the two harmless values do nothing, and the loop goes round. For all others call <code>throw_errno</code>.
</details>

<details><summary>TODO 3: how do I return a UniqueFd in a struct?</summary>
A <code>UniqueFd</code> can't be copied, only handed over: <code>return {std::move(fd), peer};</code>
</details>

<details><summary>TODO 5: one if for each command</summary>
Split the line first. Then ask for the number of words and the first word together: <code>if (words.size() == 3 &amp;&amp; words[0] == "led")</code>. The number comes first, because an empty line has no <code>words[0]</code>. The last line of the function returns <code>ERR unknown command</code>.
</details>

<details><summary>TODO 5: status and temp</summary>
<code>bench.red-&gt;get()</code> is <code>true</code> when the LED is on (module 03). For the temperature, use a <code>std::ostringstream</code> with <code>std::fixed</code> and <code>std::setprecision(1)</code>, as <code>reading_text</code> in the tutorial does. The name of the metric is not part of the reply here.
</details>

<details><summary>TODO 6: the loop</summary>
<code>while (const std::optional&lt;std::string&gt; line = read_line(fd))</code> runs as long as there is a line. Inside: make the reply, send it with <code>"\n"</code>, and return if it was <code>kGoodbye</code>.
</details>

<details><summary>TODO 7: seconds and milliseconds</summary>
<code>idle</code> is in seconds, and <code>serve_client</code> wants milliseconds. Pass it as it is. <code>std::chrono</code> converts it, because nothing can get lost in that direction (module 02).
</details>

<details><summary>TODO 7: "printed 1000 lines, and still goes round and round"</summary>
<code>tcp_accept</code> is inside your <code>try</code>. A broken listener is not the client's problem (lesson 7).
</details>

## Test it

```text
pi@sentinel:~/course/code $ ./check.sh 08
pi@sentinel:~/course/code $ SAN=1 ./check.sh 08
```

At the start, each failure names a TODO that it waits for:

```text
  FAIL  TODO 5: status shows all three LEDs as they are
        unexpected exception: TODO 5: run_command "status"
```

Later it says what your code did:

```text
  FAIL  TODO 1-2: the default address is 127.0.0.1, and others are respected
        test_tcp_server.cpp:73: bound_to(nk::tcp_listen(0)) was 0.0.0.0, expected 127.0.0.1
```

If one of your functions never returns, most tests of `tcp_accept` and `serve_client` give up after ten seconds and say what to look at. The others are stopped from outside after a minute, or three with `SAN=1`, and `check.sh` says `Timeout`. If a test program ends with neither a message nor a timeout, it has probably crashed. Then try `SAN=1`: if a memory error is behind it, the report names the line.

The lab is finished when both commands end with `6/6 passed`, `9/9 passed` and `15/15 passed`.

## On the bench

`check.sh` builds in a folder of its own. So bring `build/m08` up to date, and start the server with the real LEDs:

```text
pi@sentinel:~/course/code $ cmake --build build/m08 -j2
pi@sentinel:~/course/code $ ./build/m08/lab_led_server
Listening on 127.0.0.1:5050
```

If it says `Device or resource busy`, another program still holds the pins, perhaps `temp_desk`.

**No breadboard?** Put `NK_SIM=1` in front of the server. Then window A shows lines such as `[green] ON` in place of the LEDs.

**No laptop?** Leave the server at 127.0.0.1. Do step 1 without the tunnel, with `nc 127.0.0.1 5050` in SSH window B. Leave out step 2, because it needs a second machine. In step 3, window B plays the laptop, and you connect from a third window, C.

**1. Through the tunnel.** On the laptop, `ssh -N -L 5050:127.0.0.1:5050 pi@sentinel.local`, and in a second window there `nc 127.0.0.1 5050`. This is what a visit looks like. (We recorded it in the practice network, with simulated LEDs. The lines `OK` and `ERR` are the replies.)

```text
led red on
OK red on
status
OK red=on yellow=off green=off
temp
OK 21.0 C
led red
ERR unknown command
quit
OK bye
```

After `OK bye` the server has hung up. If your `nc` still sits there, press Ctrl-C. The tunnel doesn't end with it: press Ctrl-C in its window, too.

> **Safety:** In the next step everybody in your network can switch your LEDs, and everything you type can be read on the way. Do it at home only, never forward the port in your router, and stop the server afterwards.

**2. Directly.** Stop the server, and start it with `./build/m08/lab_led_server 5050 0.0.0.0`. Read the warning that it prints. On the laptop: `nc PI-ADDRESS 5050`.

**3. Feel the queue.** Stay connected from the laptop and type nothing. Connect from an SSH window with `nc 127.0.0.1 5050`, and enter `led green on`. Count until the LED comes on. The limit is 30 seconds, and you may give another one as the third argument.

> **Pi 4B limit:** The LEDs may stay on when the server ends. That depends on the version of the kernel (module 03). So switch them off with commands before you press Ctrl-C. Otherwise a red LED may shine for a program that is gone.

## Stretch goals

- Add a command `all off`. Write down the exact reply before you write the code.
- Let the server refuse every `led` command while the button is held down. What should the reply be?
- Start the server with a limit of 5 seconds. Write a shell loop that connects ten silent clients, and measure with `knock` how long the eleventh one waits. Work it out first.
