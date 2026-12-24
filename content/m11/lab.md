# Lab: nk/dns.hpp, a DNS client that trusts nobody

## Goal

Write `nk/dns.hpp`: build a question, read the answer, and send the whole thing over UDP. Two finished programs then use your header. `mydig` is your own small `dig`. `net_light` turns the green LED on when the internet can be reached, and the red one when it cannot. Plan about 50 minutes.

## What you already have

Everything is in `~/course/code/m11-dns/lab/starter/`:

| File | State |
|---|---|
| `include/nk/dns.hpp` | declarations, comments and the easy lines are there; eight TODOs are yours |
| `mydig.cpp`, `net_light.cpp` | finished; they work as soon as your header does |

Everything it builds on comes from modules 04, 06, 07 and 10. The AAAA case is given. It calls `inet_ntop`, a C function that turns 16 bytes into the text of an IPv6 address.

The tests use the two genuine answers from lessons 3 and 4, and messages that we built. A fake server on `127.0.0.1` plays the other side.

## Requirements

**Building a question**

1. `encode_dns_query(id, name, type)` returns the message from lesson 2. One dot at the end of the name is ignored. `ParseError` if the name has more than 253 characters, or if a label is empty or longer than 63. So `""`, `"."`, `"a..b"` and `".a"` are refused.

**Reading a name:** `detail::read_dns_name(message, reader)`

2. Labels are joined with dots. A name without labels (a single 0) is `"."`. Bytes that are not visible ASCII (`0x21` to `0x7E`), and dots inside a label, become `?`.
3. `ParseError` if a length byte is from 64 to 191, or if the name takes more than 255 bytes. Count 1 + length for every label, also behind a pointer, plus 1 for the final 0.
4. Pointers are followed, any number of them. `ParseError` if the target is not **before** the start of the current piece of the name.
5. Afterwards `reader` stands behind the name: behind the final 0, or behind the first pointer.

**Reading an answer:** `parse_dns_response(message)`

6. `ParseError` if bit `0x8000` is not set. `truncated` is bit `0x0200`, `rcode` the lowest four bits. An `rcode` other than 0 is not an exception.
7. Every answer becomes a `DnsRecord`. The value of an A record is the address as text (`ParseError` unless it has exactly 4 bytes). The value of a TXT record is all its pieces joined, bytes unchanged. Types that we do not know give `"(N bytes)"`; that line is given.
8. `ParseError` if a record used more or fewer bytes than its data length says. Records after the answers are ignored.
9. If the message is truncated and ends exactly between two records, the answers so far are returned. That line is given. Any other cut is a `ParseError`.

**Asking:** `dns_lookup(server, name, type, timeout, server_port)`

10. `detail::answers_dns_query(query, reply)` is true only if the reply is at least as long as the query, has the same id, and repeats the question. `A` to `Z` count as equal to `a` to `z`, and only those.
11. The question is sent once. Datagrams from another address or port, and replies that fail requirement 10, are ignored without extending the wait. `nullopt` when `timeout` is over.
12. A reply that passes requirement 10 but is damaged causes a `ParseError`, which the caller gets.

## Suggested path

Follow the numbers and run the tests after each one. Their names start with the TODO number.

- **TODO 1**, the question.
- **TODO 2**, a label. **TODO 3**, a pointer. Both are in `read_dns_name`; the loop around them is given.
- **TODO 4a and 4b**, the values. They have no test of their own: the tests for TODO 6 check them.
- **TODO 5**, the flags. **TODO 6**, one record. Now the genuine answer from lesson 3 can be read.
- **TODO 7**, does it belong to us? **TODO 8**, the waiting loop.

When you start on a TODO, delete its `throw` line and its `(void)` lines.

The given lines in `read_dns_name` contain a pointer to a reader: `ByteReader* source = &reader;`. All reading goes through `source->`. As long as `source` points to `reader`, the main reader moves. After `source = &elsewhere;`, only the second reader moves.

## Hints

<details><summary>TODO 1: how do I cut the name at the dots?</summary>
Loop. <code>name.find('.')</code> gives the position of the next dot, or <code>std::string_view::npos</code>. <code>name.substr(0, dot)</code> is the label, also for npos. Check it, write it, and leave the loop if there was no dot. Otherwise <code>name.remove_prefix(dot + 1)</code>. You met these calls in module 06.
</details>

<details><summary>TODO 2: in which order?</summary>
Check <code>length</code>, then add to <code>wire_size</code> and check that, then the dot, then the characters from <code>source->bytes(length)</code>. The 1 for the final 0 is already in <code>wire_size</code> at the start.
</details>

<details><summary>TODO 3: how do I get the target?</summary>
As in the demo of lesson 4: the lower six bits of <code>length</code>, shifted up by 8, OR the next byte.
</details>

<details><summary>TODO 3: the steps after the check</summary>
<code>chunk_start = target;</code> then a fresh reader, <code>elsewhere = ByteReader(message);</code> then skip with <code>elsewhere.bytes(target);</code> then <code>source = &amp;elsewhere;</code> and <code>continue;</code>
</details>

<details><summary>TODO 4b: one piece or many?</summary>
Make a second <code>ByteReader</code> on <code>data</code>. While it has bytes left, read one length byte and then that many characters. <code>to_text</code> turns them into a string.
</details>

<details><summary>TODO 6: how do I know how much was used?</summary>
Make an empty <code>DnsRecord record;</code> and fill its members one after the other, in the order of the bytes. Note <code>reader.position()</code> before you call <code>detail::read_dns_value</code>, and compare afterwards.
</details>

<details><summary>TODO 7: comparing without regard to case</summary>
A small lambda turns a byte into its lower-case form: if it is between <code>'A'</code> and <code>'Z'</code>, add <code>'a' - 'A'</code>. Then a loop over the question, or <code>std::equal</code> with your comparison as the fourth argument, as with the temperatures in lesson 5. Check the sizes before either of them.
</details>

<details><summary>TODO 8: the test with the junk takes too long</summary>
You hand <code>timeout</code> to <code>udp_receive</code> each time. Hand over what is left until <code>deadline</code>. The loop is in lesson 5.
</details>

## Test it

```text
pi@sentinel:~/course/code $ ./check.sh 11
pi@sentinel:~/course/code $ SAN=1 ./check.sh 11
```

There are two test programs, with 17 and 8 tests. All of them fail at first, each with the number of the TODO it waits for. If your parser goes round in circles, the program stops after five seconds and says so.

## On the bench

`check.sh` builds in a folder of its own. To have the programs at hand, build them once more as below; this takes your header from `lab/starter`. Start `pocket_dns` from the tutorial in one window, and ask it in another:

```text
$ cmake -S m11-dns -B build/m11 && cmake --build build/m11 -j2
$ ./build/m11/lab_mydig sentinel.home.arpa A 127.0.0.1 5300
rcode 0, 1 answers
sentinel.home.arpa  ttl 30  type 1  192.168.1.50
$ ./build/m11/lab_mydig trap.home.arpa A 127.0.0.1 5300
mydig: DNS: compression pointer does not go back
```

(The text after `mydig:` is your own.) Hold the button while you ask, and `mydig` reports `no answer` after three tries. Then stop `pocket_dns`: only one program at a time can hold the pins.

Now the real internet. `./build/m11/lab_mydig raspberrypi.com` asks the server from `/etc/resolv.conf`. Then start the light:

```text
$ ./build/m11/lab_net_light
```

It asks `1.1.1.1`, a public resolver outside your house, every ten seconds. Any proper answer means green, even "no such name". Three tries without one mean red. If the Pi has no network at all, the first try fails at once with "Network is unreachable", and the light turns red without a second one. Yellow is on while it asks. A press on the button ends the program; if a lookup is running, up to three seconds later.

Unplug the cable between your router and the internet, not the one to the Pi. Within about 15 seconds the LED turns red, and your SSH session goes on. While it is red, ask your **router** (put in its address): `./build/m11/lab_mydig example.com A 192.168.1.1`. It may still answer, from its cache. That is why `net_light` does not ask the router: its answer proves nothing about the internet.

## Stretch goals

- Let `mydig` accept an address and ask for its name: type PTR (12), and `50.1.168.192.in-addr.arpa` for 192.168.1.50. The value is a name.
- Let `net_light` time each lookup with `steady_clock`, and light yellow together with green if it took over 200 ms.
