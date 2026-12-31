# The edges of a subnet

**Where we are.** With a mask you decide between near and far (lesson 6). In the lab you will build that mask from the prefix, count the addresses of a subnet, and find its last one. In the middle of the range all this is easy. This lesson is about the edges, because there a formula breaks that looks perfectly right.

## Fence posts

Ten metres of fence with a post every metre need eleven posts. Everybody has got that wrong once. The middle of a fence is boring, and the mistakes sit at both ends. Subnets are the same: the first address, the last address, the smallest network and the largest.

## First and last

Two addresses in a subnet are special. Look at the host bits:

| Host bits | In 192.168.1.0/24 | Meaning |
|---|---|---|
| all 0 | 192.168.1.0 | the network itself |
| all 1 | 192.168.1.255 | the **broadcast address**: everybody in this subnet |
| anything else | .1 to .254 | hosts |

You know the first one: `address & mask`. For the last one, switch all host bits **on**. The host bits are where the mask has zeros. So turn the mask round with `~`, and join it with `|`:

```text
 network   192.168.1.0     c0 a8 01 00
 ~mask                     00 00 00 ff
                           ----------- OR
 broadcast 192.168.1.255   c0 a8 01 ff
```

It looks as if you only had to put 255 at the end. That is right for /24 only. Take the /20 from lesson 6, with its 12 host bits:

```text
 network   10.20.16.0      0a 14 10 00
 ~mask                     00 00 0f ff
                           ----------- OR
 broadcast 10.20.31.255    0a 14 1f ff
```

Here the third number changes too, from 16 to 31.

## How many?

A prefix of /24 leaves 32 − 24 = 8 host bits, and that makes 2⁸ = 256 addresses. Two of them are special, so 254 are left for hosts. The rule: 2 to the power of the host bits, minus 2.

A longer prefix means a **smaller** network. A /16 has 65,534 hosts, a /30 has two.

Then the rule breaks:

| Prefix | Addresses | For hosts | Why |
|---|---|---|---|
| /32 | 1 | 1 | names one single machine |
| /31 | 2 | 2 | a link between two machines. There is no "everybody else" to call |
| /0 | 2³² | 2³² − 2 | every address there is |

With "minus 2", a /31 would have no hosts and a /32 would have −1. In unsigned arithmetic, −1 is a number with twenty digits.

## The mask, and the shift that is one too far

How do you get 24 ones followed by 8 zeros? Take 32 ones, and push them to the left by the number of host bits. Zeros move in from the right:

```text
 ~0            11111111 11111111 11111111 11111111
 ~0 << 8       11111111 11111111 11111111 00000000
```

So the obvious formula is `~std::uint32_t{0} << (32 - prefix)`. For /0 it shifts a number of 32 bits by 32. All ones should fall off, and 0 should be left. Shouldn't it?

> **Common mistake:** Shifting by the full width of the type. C++ calls that **undefined behaviour**, as you know it from module 01: the language promises nothing at all. The processor may do nothing, the compiler may assume that it never happens, and both are allowed to change their minds.

## See it in C++

`demos/edge_of_the_shift.cpp` tries the obvious formula on five prefixes. Decide first what the last line has to be:

```cpp
// The obvious formula for a mask, tried on every kind of prefix. One of them breaks it.
//   edge_of_the_shift [PREFIX...]     without arguments: 24 20 31 32 0
#include <charconv>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <string_view>
#include <vector>

// Correct for 1 to 32. For 0 it shifts a 32-bit number by 32, and C++ promises nothing for that.
std::uint32_t obvious_mask(unsigned prefix) { return ~std::uint32_t{0} << (32 - prefix); }

int main(int argc, char** argv) {
  std::vector<unsigned> prefixes;
  for (int i = 1; i < argc; ++i) {
    const std::string_view text = argv[i];
    unsigned prefix = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), prefix);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size() || prefix > 32) {
      std::cerr << "usage: edge_of_the_shift [PREFIX...]     each from 0 to 32\n";
      return 2;
    }
    prefixes.push_back(prefix);
  }
  if (prefixes.empty()) prefixes = {24, 20, 31, 32, 0};

  std::cout << "prefix  host bits  obvious mask\n";
  for (const unsigned prefix : prefixes) {
    std::cout << "/" << std::left << std::setw(7) << prefix << std::setw(11) << 32 - prefix << std::right
              << std::hex << std::setfill('0') << std::setw(8) << obvious_mask(prefix) << std::dec
              << std::setfill(' ') << "\n";
  }
}
```

- `obvious_mask` is the formula from above, and nothing else.
- The prefixes come from a list at run time. That matters, as you will see.
- `std::left` and `std::setw` make columns; they are only here for your eyes.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m06/edge_of_the_shift
prefix  host bits  obvious mask
/24     8          ffffff00
/20     12         fffff000
/31     1          fffffffe
/32     0          ffffffff
/0      32         ffffffff
```

The last line is wrong. The mask for "every address there is" has become the mask for "exactly one machine". The Pi's processor looks only at the lowest five bits of the shift. 32 has five zeros there, so it shifts by 0.

It gets worse. `demos/two_zeros.cpp` uses the same formula twice, once with a 0 that the compiler can see in the source, and once with a 0 that is read at run time:

```cpp
// One formula, two zeros: the compiler can see the first, and has to read the second at run time.
// The shift by 32 is undefined, so what you see is what YOUR compiler did today, and no promise.
#include <cstdint>
#include <iomanip>
#include <iostream>

std::uint32_t obvious_mask(unsigned prefix) { return ~std::uint32_t{0} << (32 - prefix); }

int main() {
  const volatile unsigned hidden = 0;   // volatile: read it when the program runs, assume nothing
  std::cout << std::hex << std::setfill('0')
            << "known in advance  " << std::setw(8) << obvious_mask(0) << "\n"
            << "read at run time  " << std::setw(8) << obvious_mask(hidden) << "\n";
}
```

`volatile` tells the compiler to read the variable when the program runs, and to assume nothing about it. Compile it by hand, once without optimisation and once with:

```text
$ mkdir -p ~/bench
$ g++ -std=c++20 -O0 m06-how-networks-work/demos/two_zeros.cpp -o ~/bench/two_zeros
$ ~/bench/two_zeros
known in advance  ffffffff
read at run time  ffffffff
$ g++ -std=c++20 -O2 m06-how-networks-work/demos/two_zeros.cpp -o ~/bench/two_zeros
$ ~/bench/two_zeros
known in advance  00000000
read at run time  ffffffff
```

That was g++ 14.2 on a Pi 4B. Another compiler may do something else, and that is the point. One formula, one program, two results. The one that the compiler worked out in advance even looks right. So a quick test with `obvious_mask(0)` in an optimised program may tell you that all is well. Keep two things apart: what the language promises, which is nothing, and what you happened to see. **One good run proves nothing about undefined behaviour.**

The repair is dull. Treat 0 as a case of its own, before you shift.

The same trap waits when you count addresses: `1u << 32` is a shift by the full width as well. And even if it worked, 2³² doesn't fit into 32 bits. Count in 64: `std::uint64_t{1} << (32 - prefix)`. It has to be the **1** that is wide. If only the variable that receives the result has 64 bits, the shift has already happened in 32.

> **Pi 4B limit:** Your program may be built on a PC one day and run on the Pi. The two processors don't have to agree on a shift that goes too far, and neither do two versions of a compiler. Code that avoids it is the only code that behaves the same on your desk and in the field.

> **On the bench:** The memory checkers of `check.sh` find this one, too. In the lab, run `SAN=1 ./check.sh 06` with the obvious formula in place, before you repair it. You get a line that names the file, the line, and "shift exponent 32 is too large".

## Check yourself

1. A subnet is `172.16.8.0/22`. What is its broadcast address?

<details><summary>Answer</summary>10 host bits, all switched on. The low two bits of the third byte turn 8 into 11, and the last byte becomes 255: 172.16.11.255.</details>

2. How many hosts fit into a /29?

<details><summary>Answer</summary>3 host bits, so 8 addresses, minus 2: six.</details>

3. Is `std::uint64_t total = 1u << (32 - prefix);` right for /0?

<details><summary>Answer</summary>No. <code>1u</code> has 32 bits, so the shift by 32 is undefined. The 64 bits of <code>total</code> come too late: the type of a calculation comes from what goes into it, not from the variable that takes the result.</details>

## Recap

- All host bits 0 is the network, all host bits 1 is the broadcast address: `network | ~mask`.
- /31 and /32 don't follow "minus 2".
- Never shift by the full width of a type. /0 needs its own case, and 2³² needs 64 bits.

That was the arithmetic of near. The server is far, so the packet now goes to the router. But who tells the Pi which machine that is?
