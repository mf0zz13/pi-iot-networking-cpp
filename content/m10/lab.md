# Lab: find your devices

## Goal

Build `nk/udp.hpp`, your UDP toolbox, and on top of it a small discovery protocol. At the end you type `lab_finder`, and your Pi answers with its name, its address and the port of its service. Nobody types an IP address any more.

## What you already have

- The raw calls from the demos: `sendto`, `recvfrom`, the membership.
- From module 06 `Ipv4Addr::parse`, which returns `nullopt` for text that is not an address. The starter already calls it for you.
- From module 07 `resolve` and `SocketAddress`, from module 04 `ByteWriter`, `ByteReader` and `ParseError`.
- The deadline from `ask_again.cpp` (lesson 4), the loop with `MSG_DONTWAIT` from the same lesson, and the discovery rules from lesson 5.
- The starter in `m10-udp-discovery/lab/starter/`:

| File | State |
|---|---|
| `include/nk/udp.hpp` | TODO 1 to 4; `udp_socket` and `enable_broadcast` are given |
| `discovery.hpp` | TODO 5 to 8; the types, `valid_name` and `with_port` are given |
| `responder.cpp` | complete: answers questions, announces itself at the start and at every press of the button |
| `finder.cpp` | complete: asks, or listens for announcements |

**Two files need your work:** first `include/nk/udp.hpp`, then `discovery.hpp`, which is built on it. After TODO 4 the first file is finished, and half of the lab is still open.

## The discovery protocol, version 1

**Purpose.** A *finder* learns the name, address and service port of every *device* in the local network. One datagram carries exactly one message. All numbers are big-endian.

| Offset | Size | Field | Value |
|---|---|---|---|
| 0 | 2 | magic | `4E 44` ("ND") |
| 2 | 1 | version | 1 |
| 3 | 1 | kind | 1 Question, 2 Answer, 3 Announcement |
| 4 | 4 | id | see the rules |
| 8 | 2 | service port | not in a Question |
| 10 | 1 | name length *n*, 1 to 32 | not in a Question |
| 11 | *n* | name: letters, digits and `-` | not in a Question |

A Question is 8 bytes long, the others 11 + *n*. Nothing may follow. A service port of 0 means "offers no service". Example, an Answer with id 0x102 from `robot`, service port 7009:

```text
4e 44 01 02 00 00 01 02 1b 61 05 72 6f 62 6f 74
magic v  k  id          port  n  r  o  b  o  t
```

**Rules**

1. Finders send Questions to the group 239.255.42.42, port 7011. A Question to a device's own address is allowed too. The id is random and stays the same when a Question is repeated.
2. A device sends its Answer to the address and port the Question came from, with the id of the Question.
3. A device sends an Announcement, with an id of its own, to the same group, port **7012**. It may be repeated with the same id.
4. The address of the service is the sender address of the datagram, with the service port.
5. A datagram that does not follow the format is ignored. It is never answered.
6. A device with service port 0 answers and announces itself like any other. The finder lists it, with port 0. You want to know that the device exists, even if there is nothing to connect to.

Port 7012 is separate because our `udp_bind` lets only one program have a port. So a listener can run on the same Pi as a device.

## Requirements

**`nk/udp.hpp`**

1. `udp_bind` returns a socket bound to the given address and port. The address is an IPv4 address in numbers, such as `127.0.0.1` or `0.0.0.0`. Port 0 means any free port. If `bind` fails, it throws `std::system_error`, and the message contains the port. Do not set `SO_REUSEADDR`.
2. `udp_send` sends one datagram with one successful `sendto`. Errors throw `std::system_error`, for example for 65508 bytes.
3. `udp_receive` returns the next datagram with its sender. An empty datagram is a datagram. If there are more than `max_size` bytes, it returns the first `max_size`, and the rest is lost.
4. If nothing comes within `timeout`, it returns `nullopt`, and not earlier. With a timeout of 0 or less it only looks. A timeout of more than `INT_MAX` ms, about 24 days, throws `std::invalid_argument` (given), because `poll` cannot count that far. Signals (`EINTR`) neither end the wait nor make it longer.
5. `join_multicast` joins the group on the interface with the address `iface_addr`, and makes the socket **send** to groups through the same interface. Text that is not an address throws `std::invalid_argument` (given). An address outside the multicast range throws `std::system_error`; the kernel notices that for you.

**`discovery.hpp`**

6. `encode_discovery` returns the bytes of the format. A name that `valid_name` refuses throws `std::invalid_argument`. For a Question, name and port are not looked at.
7. `parse_discovery` throws `ParseError` for every datagram that is not in the format: too short, too long, wrong magic, version or kind, a bad name.
8. `answer_to` returns the bytes of the Answer to a Question. For any other datagram it returns `nullopt`, and it never throws because of the datagram.
9. `find_devices` sends the Question exactly `rounds` times, with the same id, and collects answers for `wait` after each one. It always plays all rounds.
10. It ignores what does not parse, other kinds and other ids. None of these ends or extends a round.
11. Two answers with the same service address and port are one device, whatever name they carry. The first one counts. An answer with service port 0 is listed like the others (rule 6). It returns at most `max_devices` (100).

## Suggested path

In `include/nk/udp.hpp`:

1. **TODO 1 and 2.** Expect 3/11 in `test_udp`.
2. **TODO 3, `udp_receive`.** The heart of the lab. Take your time. Expect 9/11.
3. **TODO 4, `join_multicast`.** `test_udp` passes now, with 11/11. A program that passes shows only `Passed`; the counts of all three appear when the whole lab passes.

In `discovery.hpp`:

4. **TODO 5 and 6, the format.** Expect 5/15 in `test_discovery`.
5. **TODO 7, `answer_to`.** Expect 7/15. The responder works now.
6. **TODO 8, `find_devices`.** Expect 15/15, and 2/2 in `test_responder`.

When you fill a TODO in, delete its `throw` and its `(void)…;` line.

## Hints

<details><summary>TODO 1 and 2: why must the text be ready before the call?</summary>
<code>throw_errno</code> reads <code>errno</code>, and has to do so directly after the failure (module 02). In <code>throw_errno("bind " + address.to_string())</code>, C++ makes the text first. <code>to_string()</code> calls the system library, which may change <code>errno</code>. You would then report a wrong reason.
</details>

<details><summary>TODO 2: what is MSG_NOSIGNAL for, when nobody can hang up?</summary>
For nothing, here. In module 07 it kept <code>SIGPIPE</code> from ending your program when a TCP peer had left. A UDP socket does not send that signal, so the demos pass 0. Our library sets the flag on every send, so that nobody has to think about which kind of socket needs it. It does not tell you whether anybody listens.
</details>

<details><summary>TODO 3: how do I begin?</summary>
Look at <code>wait_for_answer</code> in <code>demos/ask_again.cpp</code>. The deadline goes before the loop, the time that is left into the loop. One thing is different: with a timeout of 0 you still have to look once. So do not leave when nothing is left, but call <code>poll</code> with 0.
</details>

<details><summary>TODO 3: "never less than 0"</summary>
<code>poll</code> takes a negative number as "wait for ever". <code>std::max&lt;std::int64_t&gt;(left.count(), 0)</code> prevents that.
</details>

<details><summary>TODO 3: why MSG_DONTWAIT, when poll said that something is there?</summary>
Because <code>poll</code> only gives a hint. The table and the drawing in lesson 4, "What the demo leaves out", show the two cases and where each one leads: <code>EINTR</code> and <code>EAGAIN</code> both go back to the top of the loop.
</details>

<details><summary>TODO 3: how do I get the right size into the result?</summary>
Make the vector as big as allowed with <code>resize(max_size)</code>, receive into it, and then <code>resize</code> it to the number of bytes that <code>recvfrom</code> returned.
</details>

<details><summary>TODO 4: the test says nothing arrived</summary>
Did you call <code>setsockopt</code> twice? The membership is for receiving. <code>IP_MULTICAST_IF</code> is for sending, and the test sends with a socket that has joined.
</details>

<details><summary>TODO 8: how do the loops fit together?</summary>
A <code>for</code> loop over the rounds. In it: send, calculate the deadline, and a <code>while (true)</code> loop that receives. The inner loop has two ways out: no time left, or <code>udp_receive</code> returned <code>nullopt</code>. Give <code>udp_receive</code> the time that is left, not <code>wait</code>.
</details>

<details><summary>TODO 8: rubbish ends my round</summary>
Then the <code>try</code> is around the loop. It belongs inside, around the parsing of one datagram.
</details>

## Test it

```text
pi@sentinel:~/course/code $ ./check.sh 10
pi@sentinel:~/course/code $ SAN=1 ./check.sh 10
```

Three test programs run: `test_discovery`, `test_responder` and `test_udp`. If `test_udp` or `test_discovery` fails, it ends with a summary of what is open, and in which file. `test_responder` runs the whole lab and sends you to the other two. This is `test_discovery` after TODO 4:

```text
0/15 passed
Not passed yet in this test program:
  lab/starter/discovery.hpp: TODO 5, 6, 7, 8
The lab is finished when test_udp, test_discovery and test_responder all pass.
```

The tests use the loopback interface only. If a test hangs, the program stops itself after 25 seconds and tells you where to look.

## On the bench

Stop the doorbell from the tutorial if it still runs, because only one program can have the breadboard. Then build, and start the responder. No `sudo` is needed. The green LED says "I can be found", and yellow flashes while it announces itself:

```text
pi@sentinel:~/course/code $ cmake -S m10-udp-discovery -B build/m10
pi@sentinel:~/course/code $ cmake --build build/m10 -j2
pi@sentinel:~/course/code $ ./build/m10/lab_responder sentinel
```

In a second session, or better on a second Linux machine in your network:

```text
$ ./build/m10/lab_finder
$ ./build/m10/lab_finder listen
```

While `listen` runs, **press the button on the breadboard**. One press, one line: `sentinel is at 192.168.1.50:7009`.

Now use what you found. Port 7009 is your SNP node from module 09. Only one program can own the GPIO lines, and the responder has them, so the node runs with simulated pins and prints its LEDs. It is the program from your lab in module 09. If `build/m09` is not there any more, the first two lines build it again:

```text
pi@sentinel:~/course/code $ cmake -S m09-framing -B build/m09
pi@sentinel:~/course/code $ cmake --build build/m09 -j2
pi@sentinel:~/course/code $ NK_SIM=1 ./build/m09/lab_snp_node 0.0.0.0
```

The node begins with a warning: anyone who can reach it can switch its LEDs. That is the price of `0.0.0.0` (module 08, lesson 5). Do it at home only, and stop the node with Ctrl-C when you are done.

In another session, use the address and port that the finder printed:

```text
$ ./build/m09/lab_snp_hub 192.168.1.50 7009 "green on"
```

If you skipped the lab of module 09, leave this step out. In module 22 all of this becomes one program.

Last, look for your Pi through a bad network. The relay only listens on 127.0.0.1, so do this in two more sessions **on the Pi**, while the responder runs. First the relay:

```text
pi@sentinel:~/course/code $ ./build/m10/lossy_relay 7030 127.0.0.1 7011 40 10 10
```

Then ask it, several times:

```text
pi@sentinel:~/course/code $ ./build/m10/lab_finder ask 127.0.0.1 7030
```

How often do three rounds fail? Stop the relay with Ctrl-C at the end.

> **Safety:** The responder tells everybody in your network its name and port. Do not run it in networks that are not yours, and stop it with Ctrl-C when you are done.

Without the breadboard, put `NK_SIM=1` in front of `lab_responder`. It still announces itself once at the start.

## Stretch goals

- `lab_responder` listens for 100 ms and then looks at the button. Measure with `strace -c` how many system calls that makes in ten seconds of silence.
- Let `lab_finder` stop as soon as a device with a given name has answered. Which requirement would `find_devices` no longer meet?
