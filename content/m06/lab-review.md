# Lab walkthrough: ipv4.hpp

Finished, or stuck for more than twenty minutes? Then this page is for you. Compare it with your own version. Yours may look different and still be right; the tests decide. The full solution is in `~/course/code/m06-how-networks-work/lab/solution/include/nk/ipv4.hpp`, and `./check.sh 06 solution` runs the tests against it.

## The design in one sentence

Text is checked once, at the border, and after that the program handles only numbers. An `Ipv4Addr` cannot hold "192.168.1.300", because `parse` would never have made one.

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

`text` is a reference to a view. The function changes the caller's view and so tells the caller how far it got. The next step continues where this one stopped. The characters themselves are never copied or changed.

The order in the `while` condition is important. `digits < text.size()` comes first, and `&&` does not look at the right side if the left side is false. The other way round, the loop would read past the end of the text.

**A wrong version people write:** checking the limit after the loop.

```cpp
    ++digits;
  }
  if (value > max) return std::nullopt;     // too late
```

This passes for `256` and for `999`. But a 32-bit number that grows past its limit starts again from 0, so `4294967297` turns into 1 and is accepted. The test finds it:

```text
  FAIL  TODO 1: take_number refuses what is not a clean number
        take_number("4294967297", max 255) must be nullopt
```

If the check runs in every round, `value` is at most `max` before the multiplication. With `max` 255 it can never get near the limit of 32 bits.

**Why not `std::stoul`?** It skips spaces at the front, accepts `+` and `-`, stops silently at the first strange character, and throws when it finds no number. Each of those breaks a requirement. `std::from_chars` from module 01 would be a good choice. It is strict and reports overflow. You would still have to add the leading-zero rule.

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

Follow `192.168.1.10` through the loop:

| Part | Number | `value` afterwards |
|---|---|---|
| 0 | 192 | `0x000000C0` |
| 1 | 168 | `0x0000C0A8` |
| 2 | 1 | `0x00C0A801` |
| 3 | 10 | `0xC0A8010A` |

It is the same movement as in `ByteReader` in module 04: shift up by 8, add the next byte at the bottom.

**A wrong version people write:** leaving out the last check. Every normal address still works, so it is easy to miss:

```text
  FAIL  TODO 2: parse refuses bad addresses
        Ipv4Addr::parse("1.2.3.4.5") must be nullopt: there is a fifth part
```

A parser has two duties: to accept what is right and to refuse the rest. The second one needs its own tests, and there are always more of them.

## TODO 3: Ipv4Addr::to_string

```cpp
std::string to_string() const {
  return std::to_string(value >> 24) + '.' + std::to_string(value >> 16 & 0xFF) + '.' +
         std::to_string(value >> 8 & 0xFF) + '.' + std::to_string(value & 0xFF);
}
```

Shift the wanted byte to the bottom, then cut off everything above it. The first part needs no mask, because nothing is above it. Shifts bind tighter than `&`, so `value >> 16 & 0xFF` needs no brackets. If you like brackets, write them.

If your output is `10.1.168.192`, you started at the wrong end. That order was right for `/proc/net/route` in lesson 4, where the number was backwards. It is wrong here.

## TODO 4: Cidr::mask

```cpp
std::uint32_t mask() const {
  // Shifting a 32-bit number by 32 is undefined behaviour, so /0 needs its own case.
  return prefix == 0 ? 0 : ~std::uint32_t{0} << (32 - prefix);
}
```

`~std::uint32_t{0}` is 32 ones. Shifting left by the number of host bits pushes zeros in from the right. For /24 that is a shift by 8.

**A wrong version people write:** the same line without the special case. The result on our machine:

```text
  FAIL  TODO 4: mask, from /0 to /32
        test_ipv4.cpp:89: (Cidr{Ipv4Addr{0}, zero}.mask()) was 4294967295, expected 0
```

The mask for "everything" became the mask for "exactly one address". Do not count on that result either. In lesson 3 the same shift gave all zeros when the compiler knew the 0 in advance. That is why the test hides its 0 in a `volatile` variable: the compiler must then read it at run time and cannot work out the shift early. Three more tests fail with it, because `parse`, `contains` and `broadcast` use the mask. When several tests go red together, repair the one with the lowest number first.

With `SAN=1` the checker names the line and the reason:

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

All the strictness comes from functions you had already written. `10.0.0.0/33` is refused by the limit 32, `/08` by the leading-zero rule, and `10.0.0.0/8/8` by the check for leftovers.

**A wrong version people write:** forgetting the line with `&=`.

```text
  FAIL  TODO 5: Cidr::parse switches the host bits off
        test_ipv4.cpp:93: subnet("192.168.1.77/24").to_string() was 192.168.1.77/24, expected 192.168.1.0/24
```

Without it, one network could be written in 256 ways, and comparing two subnets would go wrong.

## TODO 6 and 7: contains and broadcast

```cpp
bool contains(Ipv4Addr address) const {
  return (address.value & mask()) == (network.value & mask());
}

Ipv4Addr broadcast() const { return Ipv4Addr{network.value | ~mask()}; }
```

`contains` is the decision from lesson 3. After `parse` the network has no host bits, so masking it again looks unnecessary. But `Cidr` is a plain struct, and a program can build `Cidr{address, 24}` itself. Such a `Cidr` keeps its host bits, and `to_string` prints them. One more AND makes that safe, and it costs nothing you could measure.

The brackets around each `&` are required. Without them, C++ would do the `==` first. The compiler warns about it with `-Wall`.

`broadcast` turns the mask round with `~`, so the ones are on the host bits, and switches them on with `|`.

## TODO 8: Cidr::usable_hosts

```cpp
std::uint64_t usable_hosts() const {
  const std::uint64_t total = std::uint64_t{1} << (32 - prefix);   // 64 bits: /0 has 2^32
  return prefix >= 31 ? total : total - 2;
}
```

**A wrong version people write:** `1u << (32 - prefix)`. The variable has 64 bits, but the shift is calculated in 32 bits, before the result is stored. For /0 it is the forbidden shift again:

```text
  FAIL  TODO 8: usable_hosts
        test_ipv4.cpp:134: subnet("0.0.0.0/0").usable_hosts() was 18446744073709551615, expected 4294967294
```

The type of a calculation comes from its operands, not from the variable that receives it.

The other classic is subtracting 2 always. Then a /31 has 0 hosts, and a /32 has 1 − 2, which in unsigned arithmetic is a number with 20 digits.

## How the two programs use it

`lanmap.cpp` contains a small example of why the header is worth having:

```cpp
for (const char* text : {"10.0.0.0/8", "172.16.0.0/12", "192.168.0.0/16"}) {
  const auto range = nk::Cidr::parse(text);
  if (range && range->contains(net.network) && range->contains(net.broadcast())) return true;
}
```

A subnet is private if its first **and** its last address are inside a private range. Take `10.0.0.0/7`. It starts inside `10.0.0.0/8` but ends at 11.255.255.255, which is somebody else's public address. A check of the first address alone would let it through.

`--hosts` counts from `network + 1` to one below the broadcast address, with an ordinary `for` loop. Addresses are numbers now.

## Where this header goes next

- **Module 18** reads packets and prints their source and destination as `Ipv4Addr`.
- **Module 19** builds a router. Its table is a list of `Cidr`, and `contains` finds the matching ones. The NAT table maps one `Ipv4Addr` and port to another.

In module 07 the operating system does the address parsing for connections, because it must also handle names and IPv6. You will recognise every step it takes.

## Before you go on

You should be able to answer these without looking:

1. What does your Pi check before it sends a packet, and with which operator?
2. Your reading does not arrive. In which order do you check, and with which commands?

For the second one: link (`link_info` or the red LED), address (`ip -br addr`), router (`ip route`, then `ping` it), far host (`ping`), program (`ss -tln` on the other side). If all of these are fine, record with `tcpdump` and look at what really travels.
