# Lab: packet.hpp, a name for every frame

## Goal

Write `nk/packet.hpp`: parsers for the Ethernet, IPv4, TCP and UDP headers, the internet checksum, a builder for pings, and `describe_frame`, which turns a frame into one line of text. Then finish `packet_socket` in `nk/raw_socket.hpp`.

Two programs in your starter folder are waiting for these headers: a sniffer and a ping. Plan about 55 minutes.

## What you already have

In `~/course/code/m18-packets/lab/starter/`:

| File | State |
|---|---|
| `include/nk/packet.hpp` | TODO 1 to 8. All structs and comments are there |
| `include/nk/raw_socket.hpp` | TODO 9. `icmp_socket()` is finished |
| `sniff.cpp`, `pi_ping.cpp` | finished; they work as soon as your headers do |

In `packet.hpp`, `IcmpHeader::parse` is finished and shows the style: make an `h`, fill it field by field from `in`, return it. `describe_tcp_flags` and `describe_icmp` are finished too, as are the ARP, IPv6 and "unknown type" parts of `describe_frame`.

An unfinished TODO throws an exception with its number. When you start on one, delete its `throw` and its `(void)` line.

## Requirements

A header parser reads one header, **options included**, and leaves the `ByteReader` at the first byte after it. Whatever is damaged throws `nk::ParseError`. The texts of your exceptions are not tested.

1. **`MacAddr::parse`** accepts exactly 17 characters: six pairs of hex digits in upper or lower case, with `:` between them. Everything else is `nullopt`, not an exception.
2. **`EthernetHeader::parse`** reads destination, source and type.
3. **`Ipv4Header::parse`** fills all fields. `ihl` stays in units of 4 bytes. `fragment_offset` is in **bytes**. It throws if
   - the version is not 4, or `ihl` is below 5,
   - the options are not completely there,
   - `total_length` is smaller than the header,
   - the payload is longer than what is left in the reader. A payload that is *shorter* than what is left is fine.

   It does not check the checksum.
4. **`TcpHeader::parse`** fills all fields. `data_offset` stays in units of 4 bytes. It throws if `data_offset` is below 5 or the options are not completely there.
5. **`UdpHeader::parse`** throws if `length` is below 8, or if it promises more data than is left in the reader.
6. **`internet_checksum`** follows lesson 4. It must work for an empty view (result `0xffff`), for an odd number of bytes, and for 300,000 bytes of `0xff`.
7. **`build_icmp_echo`** returns a complete echo request: type 8, code 0, a correct checksum, id, seq, payload. The payload may be empty or odd in length.
8. **`describe_frame`**, IPv4 part. The texts are exactly these:

| Packet | Text |
|---|---|
| a fragment, also the first one | `IPv4 A > B fragment at byte 1480` |
| TCP | `TCP A:39764 > B:9000 [PSH ACK] 11 bytes` |
| UDP | `UDP A:52694 > B:9001 3 bytes` |
| ICMP | `ICMP A > B ` and then the text of `describe_icmp` |
| any other protocol | `IPv4 A > B protocol 2` |

   `A` and `B` are the sender and the receiver as `Ipv4Addr::to_string()` writes them. The bytes at the end count data only: no headers and no Ethernet padding. The check for fragments comes before the check of the protocol. Damaged frames throw `ParseError`, also if only the inner header is damaged.
9. **`packet_socket`** returns a socket that is bound to the given interface and receives every kind of frame, as in lesson 1. An unknown interface throws `std::system_error` with `ENODEV`, and the text contains the name. Missing permission throws `std::system_error` with `EPERM`. `throw_errno` does both for you, if you call it at once. If the test may open the socket, it checks your `bind` with `getsockname()` from module 08. For a packet socket, that returns the `sockaddr_ll` with the interface and the kind of frame that you bound, here `ETH_P_ALL`.

## Suggested path

Go in the order of the numbers. The names of the tests begin with the TODO they belong to. Expect these counts in `test_packet`:

| After TODO | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 |
|---|---|---|---|---|---|---|---|---|
| passed | 2/17 | 3/17 | 7/17 | 9/17 | 10/17 | 12/17 | 13/17 | 17/17 |

TODO 9 belongs to `test_raw_socket`, 2/2.

## Hints

<details><summary>TODO 1: how do I walk through the pairs?</summary>
Pair number <code>i</code> starts at position <code>i * 3</code>, and in front of every pair except the first there must be a colon. <code>std::from_chars(start, start + 2, mac.bytes[i], 16)</code> reads one pair of hex digits straight into a byte. As in module 06, lesson 4, it returns two values, which you can take apart with <code>const auto [end, error] = …</code>: where it stopped, and an error code. <code>error == std::errc{}</code> means that it found a number.
</details>

<details><summary>TODO 1: "7:" is accepted as a pair</summary>
<code>from_chars</code> stops at the first character that does not fit and still reports success. So check both returned values: no error, and <code>end == start + 2</code>.
</details>

<details><summary>TODO 3: how do I skip options without an if?</summary>
<code>in.bytes(h.header_length() - 20)</code>. For a header without options that is <code>in.bytes(0)</code>, which does nothing. Check <code>ihl</code> before, or the subtraction wraps round.
</details>

<details><summary>TODO 3: where do the two length checks go?</summary>
At the end, after the options. Then <code>in.remaining()</code> is exactly the space for the payload, and <code>h.payload_length()</code> is given. Compare <code>total_length</code> with the header first.
</details>

<details><summary>TODO 6: how do two bytes become one number?</summary>
<code>(data[i] &lt;&lt; 8) | data[i + 1]</code>, in steps of 2, as long as <code>i + 1 &lt; data.size()</code>. If the size is odd, the last byte counts as the <b>high</b> half of a number: <code>data.back() &lt;&lt; 8</code>. Take a <code>std::uint64_t</code> for the sum.
</details>

<details><summary>TODO 7: I need the message to compute the checksum, and the checksum to build the message</summary>
Build it twice. The first time with 0 as the checksum, then compute, then build it again with the result. A small lambda with the checksum as its parameter saves you the repetition.
</details>

<details><summary>TODO 8: how do I get rid of the padding?</summary>
Do not go on reading from <code>frame</code>. Take exactly <code>ip.payload_length()</code> bytes out of it and make a second <code>ByteReader</code> for them. After <code>TcpHeader::parse</code>, its <code>remaining()</code> is the number of data bytes.
</details>

<details><summary>TODO 9: test 2 says that the protocol was 768</summary>
768 is 0x0300, and that is 3 with its bytes swapped. <code>htons</code> is missing in <code>sll_protocol</code>.
</details>

## Test it

```text
pi@sentinel:~/course/code $ ./check.sh 18
pi@sentinel:~/course/code $ SAN=1 ./check.sh 18
```

The tests use recorded frames, so they need no privileges and no network. Do not run them with `sudo`.

## On the bench

Build your sniffer and give it its one permission:

```text
pi@sentinel:~/course/code $ cmake -S m18-packets -B build/m18
pi@sentinel:~/course/code $ cmake --build build/m18 -j2
pi@sentinel:~/course/code $ cd build/m18
pi@sentinel:~/course/code/build/m18 $ sudo setcap cap_net_raw+ep ./lab_sniff
pi@sentinel:~/course/code/build/m18 $ ./lab_sniff eth0
```

It leaves out port 22, for the reason you know from lesson 1. A second argument is a filter: `./lab_sniff eth0 ICMP` or `./lab_sniff eth0 '[SYN'` shows only lines that contain this text. In a second window, run your own ping, which needs no permission:

```text
pi@sentinel:~/course/code/build/m18 $ ./lab_pi_ping 192.168.1.23 3
```

Then start `echo_light` from the tutorial in a third window and ping the Pi from the laptop. The sniffer shows a request and a reply for each blink of the yellow LED.

> **Safety:** Only your own Pi, only your own network. When you are finished, remove the permission: `sudo setcap -r ./lab_sniff`.

## Stretch goals

- Let the sniffer check the IPv4 header checksum and mark the lines where it is wrong. Why is it not a good idea to do the same for TCP?
- Count bytes per remote address for one minute, and print the five largest. Which device in your home talks to the Pi most?
- Describe ARP better: "who has … tell …". The addresses are at fixed places after the Ethernet header. Find them with `hexdump` and your own frames.
