# Lab walkthrough: `nk/ipv4.hpp`

Keep your own version open beside this text. If your tests pass and your code looks different, compare the reasons and not the letters. Passing tests are strong evidence and no proof, so check your version against the eight requirements too. The complete solution is in `m06-how-networks-work/lab/solution/include/nk/ipv4.hpp`. The failure messages below are real: each wrong version was built and tested on a Pi 4B.

## The idea behind it

Text is judged **once**, at the door. After that the program has only numbers. An `Ipv4Addr` that came out of `parse` can't be wrong, so no function behind it has to ask again.

## TODO 1: take_number

```cpp
inline std::optional<std::uint32_t> take_number(std::string_view& text, std::uint32_t max) {
  std::uint32_t value = 0;
  std::size_t digits = 0;
  while (digits < text.size() && text[digits] >= '0' && text[digits] <= '9') {
    value = value * 10 + static_cast<std::uint32_t>(text[digits] - '0');
    if (value > max) return std::nullopt;   // checked every round, so value cannot overflow
    ++digits;
  }
  if (digits == 0 || (digits > 1 && text[0] == '0')) return std::nullopt;
  text.remove_prefix(digits);
  return value;
}
```

`text` is a reference to the caller's view. `remove_prefix` moves that view along, and so the caller learns how far we got. The characters themselves are neither copied nor changed.

The order in the `while` matters. `digits < text.size()` comes first. If it is false, `&&` doesn't look at the rest, and nobody reads behind the end.

Before each multiplication, `value` is at most `max`. With a `max` of 255 it never gets near the limit of 32 bits. (With a `max` of some hundred millions it could. The comment in the code is true for the numbers in addresses, and we need no others.)

| Wrong version | What the test says |
|---|---|
| limit checked behind the loop | `take_number("4294967297", max 255) must be nullopt` |
| `value >= max` | `take_number("32", max 32) returned nullopt, but there is a good number at the front` |
| `digits == 0` forgotten | `take_number("", max 255) must be nullopt` |
| every number with a zero in front refused | `take_number("0/8", max 255) returned nullopt, …` |
| no look at `text.size()` | `the text was "192", cut out of "1925": compare with text.size() before you read a character` |

The last one is nasty. Most of your texts come from the command line, and there a zero byte stands behind the text. It stops the loop, and all looks well. If the view is a piece out of a longer text, the loop runs on into characters that belong to somebody else.

**Why not `std::from_chars`?** It would be a good choice. It is strict, reports an overflow, and says where it stopped. You would only have to add the leading zero and `max`. We wrote the loop once, because in later modules you read formats for which there is no ready-made function.

## TODO 2: Ipv4Addr::parse

```cpp
static std::optional<Ipv4Addr> parse(std::string_view text) {
  std::uint32_t value = 0;
  for (int part = 0; part < 4; ++part) {
    if (part > 0) {
      if (!text.starts_with('.')) return std::nullopt;
      text.remove_prefix(1);
    }
    const auto number = detail::take_number(text, 255);
    if (!number) return std::nullopt;
    value = value << 8 | *number;
  }
  if (!text.empty()) return std::nullopt;   // something was left over, as in "1.2.3.4x"
  return Ipv4Addr{value};
}
```

Here is `192.168.1.10` on its way through the loop:

| Round | Number | `value` afterwards |
|---|---|---|
| 0 | 192 | `0x000000c0` |
| 1 | 168 | `0x0000c0a8` |
| 2 | 1 | `0x00c0a801` |
| 3 | 10 | `0xc0a8010a` |

It is the same movement as in your `ByteReader`: up by 8, and the next byte in at the bottom.

**A wrong version people write:** leaving out the last check. Every good address still works, so it is easy to miss:

```text
  FAIL  TODO 2: parse refuses bad addresses
        Ipv4Addr::parse("1.2.3.4.5") must be nullopt: there is a fifth part
```

This is the inspector from lesson 5 who only lets people pass.

**Another one:** `value |= *number << (8 * part)`. That puts the first number at the bottom. The test compares in hex, and there you can see it: `was 0x0a01a8c0, expected 0xc0a8010a`.

## TODO 3: Ipv4Addr::to_string

```cpp
std::string to_string() const {
  return std::to_string(value >> 24) + '.' + std::to_string(value >> 16 & 0xFF) + '.' +
         std::to_string(value >> 8 & 0xFF) + '.' + std::to_string(value & 0xFF);
}
```

Move the byte you want to the bottom, and cut off what stands above it. The first part needs no mask, because nothing is above it.

Without the three masks the test says `was 192.49320.12625921.3232235786, expected 192.168.1.10`. 49320 is `0xc0a8`: the first two bytes together. The last number is the whole address.

If you get `10.1.168.192`, you began at the wrong end. That order was right in lesson 8, where the kernel had printed the number backwards. Here it is wrong.

## TODO 4: Cidr::mask

```cpp
std::uint32_t mask() const {
  // Shifting a 32-bit number by 32 is undefined behaviour, so /0 needs its own case.
  return prefix == 0 ? 0 : ~std::uint32_t{0} << (32 - prefix);
}
```

**A wrong version people write:** the same line without the special case.

```text
  FAIL  TODO 4: mask, from /0 to /32
        test_ipv4.cpp:119: hex(Cidr{Ipv4Addr{0}, zero}.mask()) was 0xffffffff, expected 0x00000000
```

`zero` is a variable in the test, marked `volatile`. That tells the compiler to read it at run time, and not to work out the shift in advance. In lesson 7 you saw that the early result may look right.

Three more tests go red with it, because `parse`, `contains` and `broadcast` use the mask. If several tests fail at once, repair the one with the lowest number first. With `SAN=1` the checker says it directly:

```text
runtime error: shift exponent 32 is too large for 32-bit type 'unsigned int'
```

## TODO 5: Cidr::parse

```cpp
static std::optional<Cidr> parse(std::string_view text) {
  const std::size_t slash = text.find('/');
  if (slash == std::string_view::npos) return std::nullopt;
  const auto address = Ipv4Addr::parse(text.substr(0, slash));
  std::string_view rest = text.substr(slash + 1);
  const auto prefix = detail::take_number(rest, 32);
  if (!address || !prefix || !rest.empty()) return std::nullopt;

  Cidr result{*address, *prefix};
  result.network.value &= result.mask();   // "192.168.1.77/24" names the network 192.168.1.0/24
  return result;
}
```

All strictness comes from functions that you had already. `/33` fails at the limit, `/08` at the leading zero, and `/8/8` at the check for leftovers.

**A wrong version people write:** forgetting the line with `&=`. The test says `was 192.168.1.77/24, expected 192.168.1.0/24`. Without it, the same network could be written in 256 ways, and comparing two of them would go wrong.

**One that isn't wrong:** leave out the check for `npos`, and all twelve tests still pass. `npos` is the largest number there is, and `npos + 1` is 0. So `rest` becomes the whole text, and no text is a clean address and a clean prefix at once. It works by luck. Whoever reads it later has to work out why. Keep the line.

## TODO 6 and 7: contains and broadcast

```cpp
bool contains(Ipv4Addr address) const {
  return (address.value & mask()) == (network.value & mask());
}
```

```cpp
Ipv4Addr broadcast() const { return Ipv4Addr{network.value | ~mask()}; }
```

After `parse`, the network has no host bits, and the second mask in `contains` looks superfluous. But `Cidr` is a plain struct, and anybody may write `Cidr{address, 24}`. The mask costs one instruction, and makes the answer right in every case.

| Wrong version | What the test says |
|---|---|
| `== network.value` without a mask | `expected (Cidr{address("192.168.1.77"), 24}.contains(address("192.168.1.3")))` |
| `address.value >= network.value` | `expected !home.contains(address("192.168.2.0"))` |
| `network.value + ~mask()` | `was 192.168.2.76, expected 192.168.1.255` |
| `network.value \| 255` | `was 10.20.16.255, expected 10.20.31.255` |

The third one works for every network from `parse`, and adds wrongly if host bits are left. `|` can switch a bit on only once.

## TODO 8: Cidr::usable_hosts

```cpp
std::uint64_t usable_hosts() const {
  const std::uint64_t total = std::uint64_t{1} << (32 - prefix);   // 64 bits: /0 has 2^32
  return prefix >= 31 ? total : total - 2;
}
```

**A wrong version people write:** `1u << (32 - prefix)`. The variable has 64 bits, and the shift is calculated in 32, before anything is stored:

```text
  FAIL  TODO 8: usable_hosts
        test_ipv4.cpp:168: subnet("0.0.0.0/0").usable_hosts() was 18446744073709551615, expected 4294967294
```

That is 1 − 2, in unsigned arithmetic. The type of a calculation comes from what goes into it.

The other classic is "always minus 2". Then a /31 has no hosts: `was 0, expected 2`.

## How the two programs use it

`lanmap.cpp` has a small example of what the header is good for:

```cpp
for (const char* text : {"10.0.0.0/8", "172.16.0.0/12", "192.168.0.0/16"}) {
  const auto range = nk::Cidr::parse(text);
  if (range && range->contains(net.network) && range->contains(net.broadcast())) return true;
}
```

A subnet is private if its first **and** its last address are in one of the ranges from lesson 12. Take `10.0.0.0/7`. It begins inside `10.0.0.0/8`, but it ends at 11.255.255.255, and that belongs to somebody else. A look at the first address alone would let it through.

`--hosts` counts from `network + 1` to just below the broadcast address, with an ordinary `for`. Addresses are numbers now. That is right up to /30. In a /31 and a /32 the ends are hosts themselves (lesson 7), and the loop would print none. There is no shared network to map there anyway, so the program refuses both.

## Where this header goes next

| Module | Uses it for |
|---|---|
| 07 | an address from the command line, for your first connection |
| 10 | the broadcast address, to call everybody |
| 11 | the addresses in the answers of a name server |
| 18 | sender and destination in recorded packets |
| 19 | your own router: its table is a list of `Cidr`, and `contains` finds the lines that fit |

It never changes again. That is why the edges had to be right today.

## Before you go on

Your reading doesn't arrive. In which order do you look, and with which command? Say it aloud before you read on.

| Question | Command | Lesson |
|---|---|---|
| Is there a link? | `./build/m06/link_info`, or the red LED | 2 |
| Do I have an address? | `ip -br addr` | 6, 9 |
| Do I know a router? | `ip route`, or the yellow LED | 8 |
| Does the router answer? | `ping` its address | 3, 8 |
| Does the far machine answer? | `ping` its address | 8 |
| Does a program listen there, with TCP? | `nc -v ADDRESS PORT` from here, `ss -tln` over there | 10 |
| Does a program wait there, with UDP? | `ss -uln` over there. Then send it something you know, and see whether it arrives: a send without an error proves nothing | 11 |

If all of this is fine, record with `tcpdump`, and look at what really travels. From module 07 on, the program at the other end of `nc` is your own.
