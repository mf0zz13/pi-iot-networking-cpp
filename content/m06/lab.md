# Lab: `nk/ipv4.hpp`

## Goal

Write a type for an IPv4 address and a type for a subnet. Text comes in, is read strictly, and becomes a number. After that, "is this address in my network?" is one line of code. Two small programs then use your header: a subnet calculator, and a map of your own network. The tests need no network.

## What you already have

- From lesson 4: joining four bytes to one number, and taking them out again.
- From lesson 5: the four ways to be careless, and `std::string_view` with `starts_with`, `remove_prefix` and `empty`.
- From lesson 6: the mask and the comparison. From lesson 7: the last address, the count, and the shift that is one too far.
- The starter, in `m06-how-networks-work/lab/starter`:

| File | What to do |
|---|---|
| `include/nk/ipv4.hpp` | TODO 1 to 8 |
| `subnet.cpp`, `lanmap.cpp` | nothing; they work as soon as your header does |

These parts of the header are done:

| Given | What it does |
|---|---|
| `struct Ipv4Addr` | one address: a `std::uint32_t` called `value`, in host order |
| `struct Cidr` | one subnet: an `Ipv4Addr` called `network`, and an `unsigned` called `prefix` |
| `Cidr::to_string()` | `192.168.1.0/24`; it calls your `Ipv4Addr::to_string` |
| `auto operator<=>(const Ipv4Addr&) const = default;` | asks the compiler to write `==`, `<`, `>` and the others for you, by comparing `value`. You don't need to know more about `<=>` in this course |

All commands start in `~/course/code`:

```text
pi@sentinel:~ $ cd ~/course/code
pi@sentinel:~/course/code $ nano m06-how-networks-work/lab/starter/include/nk/ipv4.hpp
```

Please leave `netkit/include/nk/ipv4.hpp` closed until you are finished. It is the solution.

## Requirements

1. **`detail::take_number(text, max)`** reads a decimal number from the front of `text`.
   - It stops at the first character that isn't a digit from `0` to `9`, or at the end of `text`. Neither is an error.
   - It returns `nullopt` if there is no digit at the front, if the number is above `max`, or if it has more than one digit and begins with `0`. So `"0"` is fine, and `"00"` and `"010"` are not.
   - A number of any length is judged correctly. `"4294967297"` is above 255, and must not turn into 1. (`max` is never more than 255 in this lab.)
   - If it succeeds, it removes the digits that it used from `text`: `"192.168"` becomes `".168"`. If it fails, nobody looks at `text` any more.
2. **`Ipv4Addr::parse(text)`** accepts exactly four numbers from 0 to 255, with one dot between each two. Everything else gives `nullopt`: spaces, signs, a missing or empty part, a fifth part, any character left over at the end. The first number ends up in the highest 8 bits.
3. **`Ipv4Addr::to_string()`** is the way back: `"192.168.1.10"` for `0xC0A8010A`.
4. **`Cidr::mask()`** returns `prefix` ones, followed by zeros. For `/0` that is 0, and for `/32` it is `0xFFFFFFFF`.
5. **`Cidr::parse(text)`** accepts an address, a `/`, and a prefix from 0 to 32. The rules for numbers are the same, so `/08` is refused. Nothing may follow the prefix. It switches the host bits off: `"192.168.1.77/24"` gives the network `192.168.1.0/24`.
6. **`Cidr::contains(address)`** is true if the address has the same network bits. The network address and the broadcast address are inside, too.
7. **`Cidr::broadcast()`** returns the address with all host bits on. For a /32 that is the address itself.
8. **`Cidr::usable_hosts()`** returns the number of addresses minus 2. For /31 it returns 2, and for /32 it returns 1. For /0 it returns 4294967294.

For 6 and 7: a program can also build a `Cidr` by hand, such as `Cidr{address, 24}`, and then host bits may be left in `network`. Both functions have to give the right answer all the same. The prefix is always from 0 to 32.

Bad text never throws an exception here. "No address" is an ordinary answer, and `std::optional` says that.

## Suggested path

Follow the numbers, and run `./check.sh 06` after each one. TODO 4 comes before TODO 5, because `Cidr::parse` needs the mask.

| After | Function | Tests passed |
|---|---|---|
| the start | – | 0/12 |
| TODO 1 | `take_number` | 3/12 |
| TODO 2 | `Ipv4Addr::parse` | 5/12 |
| TODO 3 | `Ipv4Addr::to_string` | 6/12 |
| TODO 4 | `Cidr::mask` | 7/12 |
| TODO 5 | `Cidr::parse` | 9/12 |
| TODO 6 | `Cidr::contains` | 10/12 |
| TODO 7 | `Cidr::broadcast` | 11/12 |
| TODO 8 | `Cidr::usable_hosts` | 12/12 |

When you fill in a function, delete its `throw`, and the `(void)` lines if there are any. A `(void)name;` only stops the compiler from complaining about an unused name.

If `check.sh` ends with `BUILD FAILED`, no test has run yet. Read the first error: it names a file and a line, and that is nearly always the function you changed last.

## Hints

<details><summary>TODO 1: how do I count and calculate at the same time?</summary>
Keep two variables: the value, and how many digits you have used. In each round look at <code>text[digits]</code>, but ask first whether <code>digits &lt; text.size()</code>. <code>text[digits] - '0'</code> is the value of the digit.
</details>

<details><summary>TODO 1: the compiler complains about a conversion</summary>
The difference of two characters is an <code>int</code>. Turn it into a <code>std::uint32_t</code> with <code>static_cast</code> before you add it.
</details>

<details><summary>TODO 1: where does the check for the leading zero go?</summary>
Behind the loop. By then you know how many digits there were. The case to refuse: more than one digit, and the first one is <code>'0'</code>. Remove the digits from <code>text</code> only after all checks.
</details>

<details><summary>TODO 2: three dots, but four numbers?</summary>
Go round four times. In every round but the first, the text has to begin with a dot, and you remove it. Then take a number. And after the last round: what must be true about <code>text</code>?
</details>

<details><summary>TODO 2: how do four numbers become one?</summary>
Begin with 0. In each round move what you have up by 8 bits, and join the new number with <code>|</code>. The first number is moved three times, and ends up on top.
</details>

<details><summary>TODO 3: a part is far above 255</summary>
After the shift, the higher bytes are still there. Cut them off with <code>&amp; 0xFF</code>. Then <code>std::to_string</code> makes the text of each part.
</details>

<details><summary>TODO 4: the mask for /0 is wrong</summary>
Lesson 7, "the shift that is one too far". Treat 0 as a case of its own before you shift.
</details>

<details><summary>TODO 5: which steps, in which order?</summary>
<code>text.find('/')</code> gives the position of the slash, or <code>std::string_view::npos</code> if there is none. <code>text.substr(0, slash)</code> is the address, and <code>text.substr(slash + 1)</code> is the rest. Read both, and make sure that nothing is left. Then build the <code>Cidr</code>, and join its network with its own mask by <code>&amp;</code>.
</details>

<details><summary>TODO 6: it works, except for a Cidr that was built by hand</summary>
There the network still has host bits. Put the mask on <strong>both</strong> sides of the comparison.
</details>

<details><summary>TODO 8: the result for /0 is a huge number</summary>
The shift happened in 32 bits. Begin with <code>std::uint64_t{1}</code>, and shift that.
</details>

## Test it

```text
pi@sentinel:~/course/code $ ./check.sh 06
pi@sentinel:~/course/code $ SAN=1 ./check.sh 06
```

At the start each failure names the TODO that it waits for:

```text
  FAIL  TODO 1: take_number uses up the digits and leaves the rest
        unexpected exception: TODO 1: take_number
```

Later it says what your code did. This is what you see if you check the limit behind the loop:

```text
  FAIL  TODO 1: take_number refuses what is not a clean number
        take_number("4294967297", max 255) must be nullopt
```

The lab is finished when both commands end with `12/12 passed`. If the second one stops before the tests, with a message about Valgrind, then a tool is missing on your Pi, and your header hasn't been judged yet. Module 01, lesson 6, has a table for that. Repair it, and run the second command again: it finds mistakes that the first one can't see.

## On the bench

Now your header runs on the real Pi. `check.sh` builds in a folder of its own, so bring `build/m06` up to date first. Then give the calculator the address and prefix that `ip -br addr` shows:

```text
pi@sentinel:~/course/code $ cmake --build build/m06 -j2
pi@sentinel:~/course/code $ ./build/m06/lab_subnet 192.168.1.50/24 203.0.113.10
network    192.168.1.0/24
mask       255.255.255.0
broadcast  192.168.1.255
hosts      254
203.0.113.10 is outside
```

And now the map of your own network.

> **Safety:** The next command knocks at every address of a network. Do that only in a network that is yours, and not at work, at school or in a hotel. `lab_lanmap` takes private networks from /22 to /30, and refuses the rest: public addresses, more than 1022 hosts, and /31 and /32, where there is nobody to map. But it can't know whose network you are in. You do.

Let `link_lights` from the tutorial watch meanwhile, in a second SSH window. It is in another folder, so give the whole path: `~/bench/link_lights eth0`. Without a breadboard: `NK_SIM=1 ~/bench/link_lights eth0 60`. On Wi-Fi, write `wlan0` in place of `eth0` in both. If the light leaves green while the pings run, the map is worth nothing, and you start again. If it stays green, your own link and route were there. It says nothing about a neighbour that is missing. Press the button at the end, so that the pins are free again.

The neighbour table knows only the machines with which the Pi has spoken lately (lesson 3). So say hello to everybody first. `--hosts` prints every host address of the subnet, one per line. `xargs` starts one `ping` for each, and puts the address where `{}` stands. `-P 16` lets 16 run at the same time:

```text
$ ./build/m06/lab_lanmap 192.168.1.0/24 --hosts | \
    xargs -P 16 -I{} ping -c 1 -W 1 {} > /dev/null
$ ./build/m06/lab_lanmap 192.168.1.0/24
192.168.1.1      3c:84:6a:10:22:01
192.168.1.23     a4:c3:f0:5d:88:21
2 neighbours in 192.168.1.0/24
```

For a /24 that takes about 16 seconds. This output is from the practice network. Yours lists your router, your laptop and your phone. Find out which is which. (Phones often invent a MAC address for each network, for privacy.) Machines that ignore pings are in the list as well, because they have to answer ARP. The Pi itself is missing: nobody is their own neighbour.

The map shows what this Pi has noted lately, and no more. A phone that sleeps is missing, and is lying on the table all the same. A machine that was switched off a minute ago may still be there: the note is old (lesson 3). `ip neigh` shows which notes are fresh.

> **Pi 4B limit:** 254 pings at once would be 254 processes, and on a Pi with 2 GB of memory you would feel that. 16 at a time are quick enough, and nobody notices them.

## Stretch goals

- Let `lab_subnet` print the first and the last host address too. What is right for /31 and /32?
- Print the neighbours sorted by address. Collect them in a `std::vector`, and use `std::sort` from `<algorithm>`; `<=>` is there already.
- Run the map twice, a few minutes apart, and report which devices are new. Phones sleep, so expect surprises.
