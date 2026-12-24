# Lab: ipv4.hpp, addresses and subnets as numbers

## Goal

Write `nk/ipv4.hpp`: a type for an IPv4 address and a type for a subnet. Text comes in, is checked strictly, and becomes a number. After that, "is this address in my network?" is one line of code.

Two small programs then use your header: a subnet calculator and a map of your own network. Plan about 55 minutes.

## What you already have

Everything is in `~/course/code/m06-how-networks-work/lab/starter/`:

| File | State |
|---|---|
| `include/nk/ipv4.hpp` | the declarations and comments are there; eight function bodies are yours |
| `subnet.cpp`, `lanmap.cpp` | finished; they work as soon as your header does |

Two parts of the header are given:

- `Cidr::to_string()`.
- `auto operator<=>(const Ipv4Addr&) const = default;` This one line asks the compiler to write `==`, `<`, `>` and the other comparisons, by comparing `value`. Addresses then sort as numbers. You do not need to know more about `<=>` for this course.

Values are in **host order**: `192.168.1.10` is the number `0xC0A8010A`. No byte order is involved until an address goes into a packet.

## Requirements

1. **`detail::take_number(text, max)`** reads a decimal number from the front of `text`.
   - It stops at the first character that is not a digit `0` to `9`. That is not an error.
   - It returns `nullopt` if there is no digit at the front, if the value is above `max`, or if the number has more than one digit and starts with `0`. So `"0"` is fine; `"00"` and `"010"` are not.
   - Very long numbers, such as `4294967297`, are refused and never wrap round.
   - On success it removes the digits it used from `text`: `"192.168"` becomes `".168"`. After a failure, the content of `text` does not matter.
2. **`Ipv4Addr::parse`** accepts exactly four numbers from 0 to 255 with one dot between them. Anything else is `nullopt`: spaces, signs, missing or empty parts, a fifth part, any character left over at the end.
3. **`Ipv4Addr::to_string`** is the reverse, without leading zeros.
4. **`Cidr::mask`** returns `prefix` ones followed by zeros. `/0` gives 0, `/32` gives `0xFFFFFFFF`.
5. **`Cidr::parse`** accepts an address, a `/`, and a prefix from 0 to 32. The rules for numbers are the same, so `/08` is refused. Nothing may follow the prefix. The host bits are switched off: `"192.168.1.77/24"` gives the network `192.168.1.0/24`.
6. **`Cidr::contains`** is true if the address has the same network bits. The network address and the broadcast address count as inside. A `Cidr` built by hand may have host bits left in `network`; ignore them.
7. **`Cidr::broadcast`** returns the address with all host bits set. For a /32 that is the address itself.
8. **`Cidr::usable_hosts`** returns the number of addresses minus 2. For /31 it returns 2 and for /32 it returns 1. For /0 it returns 4294967294.

Bad input is never an exception here. Text typed by a person is often wrong, so "no address" is a normal answer, and `std::optional` says that.

## Suggested path

Do the TODOs in the order of their numbers, and run the tests after each one. The test names start with the TODO number. TODO 4 comes before TODO 5, because `Cidr::parse` needs the mask. Several later tests use `Cidr::parse`, so they stay red until TODO 5 works.

When you start on a TODO, delete its `throw` line and its `(void)` lines. The `(void)` lines only keep the compiler quiet about unused parameters.

## Hints

<details><summary>TODO 1: how do I count and calculate at the same time?</summary>
Keep two variables: the value, and how many digits you have seen. In each round look at <code>text[digits]</code>, but first make sure that <code>digits &lt; text.size()</code>. The character <code>'7'</code> minus the character <code>'0'</code> is the number 7.
</details>

<details><summary>TODO 1: where does the leading-zero check go?</summary>
After the loop. By then you know how many digits there were. The case is: more than one digit, and the first one is <code>'0'</code>. Remove the digits from <code>text</code> only after all checks.
</details>

<details><summary>TODO 2: how do I handle three dots but four numbers?</summary>
Loop over the four parts. Before every part except the first, the text must start with a dot; remove it. Then take a number. After the loop, what must be true about <code>text</code>?
</details>

<details><summary>TODO 2: how do the four numbers become one?</summary>
Begin with 0. For each part, shift what you have up by 8 bits and OR the new number in. The first part is shifted three times and ends up on top.
</details>

<details><summary>TODO 4: my mask for /0 is wrong</summary>
See the "Common mistake" box in lesson 3. A shift by 32 is not allowed. Treat 0 separately before you shift.
</details>

<details><summary>TODO 5: which steps, in which order?</summary>
<code>text.find('/')</code> gives the position, or <code>std::string_view::npos</code> if there is none. <code>text.substr(0, slash)</code> is the address and <code>text.substr(slash + 1)</code> is the rest. Parse both, check that nothing is left, build the <code>Cidr</code>, then AND its network with its own mask.
</details>

<details><summary>TODO 8: the /0 result is a huge wrong number</summary>
2 to the power of 32 does not fit in 32 bits. Start with <code>std::uint64_t{1}</code> and shift that.
</details>

## Test it

```text
pi@sentinel:~ $ cd ~/course/code
$ ./check.sh 06
```

At the beginning the count is `0/11 passed`, and each failure names the TODO it waits for:

```text
  FAIL  TODO 1: take_number uses up the digits and leaves the rest
        unexpected exception: TODO 1: take_number
```

Later a failure shows the line in `lab/tests/test_ipv4.cpp`, what your code returned, and what was expected. You are done when the last line is:

```text
11/11 passed
```

Then run the memory checkers too. They also report forbidden shifts:

```text
$ SAN=1 ./check.sh 06
```

## On the bench

Your header now runs on the real Pi. `check.sh` has also built the two programs, in a folder of its own under `build`. First the calculator, with the address and prefix that `ip -br addr` shows:

```text
$ cd ~/course/code/build/m06-how-networks-work-starter-OFF
$ ./lab_subnet 192.168.1.50/24 203.0.113.10
network    192.168.1.0/24
mask       255.255.255.0
broadcast  192.168.1.255
hosts      254
203.0.113.10 is outside
```

Then the map. The kernel's neighbour table knows only the machines the Pi has recently spoken to, so say hello to everyone first. `--hosts` prints every host address, one per line. `xargs` starts one `ping` for each line and puts the line where `{}` stands. `-P 16` allows 16 at the same time:

```text
$ ./lab_lanmap 192.168.1.0/24 --hosts | \
    xargs -P 16 -I{} ping -c 1 -W 1 {} > /dev/null
$ ./lab_lanmap 192.168.1.0/24
192.168.1.1      3c:84:6a:10:22:01
192.168.1.23     a4:c3:f0:5d:88:21
2 neighbours in 192.168.1.0/24
```

For a /24 this takes about 16 seconds. The output comes from the practice network; yours will list your router, laptop and phone. Find out what each one is. Machines that ignore ping still appear, because they must answer ARP. The Pi itself is missing: it is not its own neighbour.

> **Safety:** Map only your own network. Not the one at work, at school or in a hotel. The program refuses public addresses and networks with more than 1022 hosts, but it cannot know whose network you are on. You must.

Keep `link_lights` from the tutorial running in a second SSH window while you do this. While it shows green, a missing neighbour is really missing.

## Stretch goals

- Let `lab_subnet` also print the first and the last usable address. What is right for /31 and /32?
- Print the neighbours sorted by address. `operator<=>` is there already.
- Run the map twice, a few minutes apart, and report which devices are new. Phones sleep, so expect surprises.
