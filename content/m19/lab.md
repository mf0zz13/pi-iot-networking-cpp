# Lab: a router of your own

## Goal

Write `nk/tun.hpp` and `nk/router.hpp`: the cable into your program, the routing table, the TTL, and the two tables that learn. Then write the one function that puts them together. At the end `lab_tunrouter` connects two networks, and every packet between them passes through your decisions.

## What you already have

- From lesson 3: the three steps to a TUN device. From lesson 2: longest prefix and the checksum rule. From lesson 4: what a switch and NAT must remember.
- `Ipv4Addr` and `Cidr` (module 06), `Ipv4Header`, `MacAddr` and `internet_checksum` (module 18). A `ByteReader` (module 04) takes the `std::span` of your parameter as it is.
- The starter in `m19-pi-router/lab/starter/`:

| File | State |
|---|---|
| `include/nk/tun.hpp` | TODO 1 |
| `include/nk/router.hpp` | TODO 2 to 7; `RoutingTable::add` and the constructors are given |
| `forward.hpp` | TODO 8; the types and `icmp_error` are given |
| `translate.hpp` | complete: NAT for whole packets, uses your `NatTable` |
| `tunrouter.cpp` | complete: descriptors, event loop, LEDs |

Two helpers of the standard library that are new here:

```cpp
std::map<std::string, int> stock{{"red", 0}, {"green", 7}};
bool has_red = stock.contains("red");   // true: the key is there
std::erase_if(stock, [](const auto& item) {
  return item.second == 0;   // true: remove this pair
});                          // first is the key, second the value
```

In `RoutingTable` and `MacTable` a *port* is the number of one of your own interfaces. In `NatTable` it is a TCP or UDP port.

## Requirements

**`open_tun`**

1. A name of 16 characters or more throws `std::system_error` with the code `ENAMETOOLONG` (an `errno` value from `<cerrno>`, "File name too long"), before anything is opened. 15 characters are fine.
2. It creates a TUN device, or a TAP device if `tap` is true, always with `IFF_NO_PI`. It returns the descriptor and the name that the kernel really used. With an empty name the kernel chooses, for example `tun0`.
3. If a system call fails, it throws `std::system_error` through `throw_errno`.

**`RoutingTable` and `decrement_ttl`**

4. `lookup` returns the port of the route with the longest prefix that contains the address, in whatever order the routes were added. No route: `nullopt`. (The given `add` keeps each network once: adding it again replaces the port.)
5. `decrement_ttl` lowers the TTL by one, adjusts the header checksum and returns `true`. No other byte changes. This holds for headers with options too.
6. With TTL 1 or 0 it returns `false` and changes nothing.
7. A header that arrived damaged must still have a wrong checksum afterwards. If the data is not an IPv4 packet, it throws `ParseError`.

**`MacTable`**

8. `learn` remembers port and time of a device. A device that is heard on another port has moved. Group addresses (lowest bit of the first byte is 1) are ignored.
9. `lookup` returns `nullopt` for an unknown device and for one that was last heard more than `max_age` ago. Exactly `max_age` still counts.
10. The table holds at most `kMaxEntries` (4096) devices. If it is full and a new device appears, entries older than `max_age` are removed. If that frees nothing, the new device is not learned. Known devices can still move.

**`NatTable`**

11. `outbound` returns the public address with a public port. The first endpoint gets `first_port`, each new one the next number. The same endpoint always gets the same port.
12. After 65535, a new endpoint throws `std::runtime_error`, every time. Known endpoints keep working.
13. `inbound` returns the endpoint behind a public port, or `nullopt`.

**`decide`** answers four questions in this order. The first "no" ends it:

| Question | If not |
|---|---|
| Healthy IPv4 packet, checksum 0 over the whole header with options? | `Damaged` |
| Is there a route to the receiver? | `NoRoute` |
| Is there time to live left? | `Expired` |
| | otherwise `Forward` with the port |

14. Only for `Forward` is the packet changed (requirement 5). `decide` never throws because of a packet.

## Suggested path

| TODO | Then expect |
|---|---|
| 1 `open_tun` | `test_tun` 5/5 |
| 2 `RoutingTable::lookup` | `test_router` 2/6 |
| 3 `decrement_ttl` | `test_router` 6/6 |
| 4 and 5 `MacTable` | `test_tables` 4/7 |
| 6 and 7 `NatTable` | `test_tables` 7/7 |
| 8 `decide` | `test_forward` 5/5 |

TODO 8 needs 2 and 3. The two learning tables can wait until the router runs. When you fill a TODO in, delete its `throw` and the `(void)` lines.

## Hints

<details><summary>TODO 1: how do I get an error code that no call has set?</summary>
<code>errno</code> is an ordinary place to write to: <code>errno = ENAMETOOLONG;</code> and then <code>throw_errno</code>.
</details>

<details><summary>TODO 1: a warning about the flags</summary>
<code>ifr_flags</code> is a <code>short</code>, and the constants are <code>int</code>. Combine them in brackets and convert once with <code>static_cast&lt;short&gt;(…)</code>.
</details>

<details><summary>TODO 2: without sorting</summary>
Keep a pointer to the best route so far, <code>nullptr</code> at the start. A route replaces it if it contains the address and there is no best one yet, or if its prefix is longer.
</details>

<details><summary>TODO 3: which number is "before"?</summary>
TTL and protocol together: <code>(ttl &lt;&lt; 8) | protocol</code>. "After" is the same with a TTL one lower. Cut every <code>~x</code> back to 16 bits with <code>&amp; 0xFFFF</code>. Then add the carries back in with a <code>while</code> loop, as in <code>repair</code> in lesson 4.
</details>

<details><summary>TODO 4: in which order?</summary>
Group address first, then the limit, then remember. The limit matters only for a device that is <b>not</b> in the table yet. In <code>std::erase_if(entries_, …)</code>, <code>item.second</code> is an <code>Entry</code>, so <code>item.second.seen</code> is the time.
</details>

<details><summary>TODO 6: the port after 65535</summary>
Look at the type of <code>next_port_</code>. It is wider than a port, so it can become 65536, and you can ask whether it has.
</details>

<details><summary>TODO 8: where does the ParseError come from?</summary>
From <code>Ipv4Header::parse</code>. Put a <code>try</code> around everything. <code>ip.header_length()</code> tells you how many bytes the checksum covers.
</details>

## Test it

```text
pi@sentinel:~/course/code $ ./check.sh 19
pi@sentinel:~/course/code $ SAN=1 ./check.sh 19
```

At the end you want `5/5`, `6/6`, `7/7` and `5/5 passed`. None of this needs `sudo`, and it does not touch your network. Four tests of `test_tun` create interfaces in a private network namespace. If your system does not allow that without `sudo`, they are **skipped**, and `check.sh` still counts them as passed. Its output does not show the difference. To see whether they ran, start the program yourself:

```text
$ sudo ./build/m19-pi-router-starter-OFF/test_tun
```

If you see `SKIP`, those four have not tested anything. (`check.sh` builds in the folder `build`. If you have set `BUILD_ROOT`, look there.) Do not start `check.sh` itself with `sudo`: the build folder would then belong to root.

## On the bench

Start your router on the Pi with the breadboard. Green means running, yellow means a packet was forwarded, red means one was dropped.

```text
$ sudo ./build/m19-pi-router-starter-OFF/lab_tunrouter
tunL and tunR are ready. Now: sudo bash demos/rooms.sh router
```

In a second window, from the folder `m19-pi-router`:

```text
$ sudo bash demos/rooms.sh router
$ sudo ip netns exec left ping -c 1 10.2.0.2
$ sudo ip netns exec left ping -c 1 -t 1 10.2.0.2
$ sudo ip netns exec left ping -c 1 192.0.2.1
```

The first ping is answered with `ttl=63`: that one is yours. For the other two, `10.1.0.1` complains with "Time to live exceeded" and "Destination Net Unreachable". The router does not answer pings to its own addresses.

Then restart the router with `--hide` and run `rooms.sh router` again. Remove the default route of `right` with `sudo ip -n right route del default`, and ping from `left`. It works, because `right` sees only its neighbour 10.2.0.1. Without `--hide` the same ping gets no answer. Clean up with Ctrl-C and `sudo bash demos/rooms.sh down`.

If you have a laptop with a cable, build the real thing with lesson 5 and let `router_lights` show it. Keep the order of the seven steps, and do not switch anything on before `way-back.timer` is in the list. **On the Pi 4B, the two interfaces `eth0` and `wlan0` are also your only two ways in.**

**Without the breadboard:** `sudo NK_SIM=1 ./build/…/lab_tunrouter`.

## Stretch goals

- Let the router answer pings to 10.1.0.1 and 10.2.0.1. `ghost.cpp` shows how.
- Give `NatTable` a time for each entry and let idle ones expire. Do this in a copy, so that the tests still fit the original.
- Build a switch: two TAP devices, your `MacTable`, and flooding. With only two ends flooding is easy; add a third.
