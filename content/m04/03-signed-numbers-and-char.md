# Below zero: two's complement, and the char that changes on a Pi

**Where we are.** Lesson 1 gave every pattern of bits one value, and lesson 2 took patterns apart. Both only knew numbers from zero upwards. The porch report ends with `ff 38`, and the sender says it is a temperature in hundredths of a degree, and that it is freezing outside. This lesson finds the minus sign.

## Negative numbers without a minus sign

A bit is 0 or 1. There is no third state for "minus". So we have to agree that some of the patterns mean negative numbers.

Think of a mechanical counter with four decimal wheels that shows `0000`. Turn it back by one and it shows `9999`. If everybody agrees that `9999` means "one below zero", you have a negative number without a minus sign, and counting still works: one step forward from `9999` gives `0000`.

Computers do the same with bits. The agreement is called **two's complement**. Here it is with four bits:

```text
 pattern   unsigned   signed
 0111      7           7     largest positive
 0110      6           6
  ...
 0001      1           1
 0000      0           0
 1111      15         -1     one step back from zero
 1110      14         -2
  ...
 1000      8          -8     most negative
```

> **Key term — sign bit:** the top bit of a signed number. If it is 1, the number is negative. It is more than a minus sign, because it changes what the whole pattern is worth.

The rule for reading a number by hand:

**If the top bit is 0, read the number as usual. If it is 1, read it as usual and then subtract 2 to the power of the number of bits.**

For four bits you subtract 16. So `1110` is 14 − 16 = −2.

For a 16-bit number you subtract 65536. Now take `ff 38`. The first byte is the more significant one, so the four hex digits are `ff38`. Each hex digit is worth 16 times the one to its right:

```text
 f × 4096  = 15 × 4096 = 61440
 f ×  256  = 15 ×  256 =  3840
 3 ×   16  =                48
 8 ×    1  =                 8
                         -----
                         65336

 top bit is 1, so:  65336 - 65536 = -200
```

Minus 200 hundredths is **−2.00 °C**. It is freezing on the porch.

**On paper.** Write −2.00 °C on your sheet under bytes 4 and 5. Then go the other way and encode −1.00 °C, which is −100. Add 65536, then divide by 16 again and again. The result is in question 1.

## The pattern does not know its type

`ff38` is 65336 **and** −200. The bits are the same. The type you read them with decides. This is why a format description must say "signed 16-bit" and not only "16-bit".

C++ knows the rule for whole types. If you have the pattern in a `std::uint16_t`, then `static_cast<std::int16_t>(raw)` gives the signed reading.

It cannot help with odd sizes. Some sensors send 12-bit numbers, and you will meet one in module 05. Put a 12-bit −1 (`fff`) into a 16-bit variable, and the top bit of the *variable* is 0. C++ reads 4095.

> **Key term — sign extension:** making a signed number wider without changing its value. If the sign bit is 1, all the new upper bits must become 1 as well. The 4-bit `1110` (−2) becomes the 8-bit `1111 1110` (−2).

You can do this by copying the sign bit upwards, or by using the subtract rule from above. Both give the same number. In the lab you write one function that does it for any width.

```cpp
// Lesson 3 — negative numbers: one bit pattern, two readings.
#include <cstdint>
#include <iomanip>
#include <iostream>

// Read a 4-bit pattern (0..15) as a signed number, exactly as we did on paper:
// if the top bit is set, the pattern stands for 16 less than it seems.
int signed4(unsigned pattern) {
  const int value = static_cast<int>(pattern & 0x0F);
  return (pattern & 0x08) != 0 ? value - 16 : value;
}

int main() {
  std::cout << "4 bits   unsigned   signed\n";
  for (unsigned p : {0x0u, 0x1u, 0x7u, 0x8u, 0x9u, 0xEu, 0xFu}) {
    std::cout << "  0x" << std::hex << p << std::dec << std::setw(12) << p << std::setw(9)
              << signed4(p) << "\n";
  }

  // The compiler knows this rule for whole types: 8, 16, 32 and 64 bits.
  const std::uint16_t raw = 0xFF38;
  std::cout << "\n0xff38 as uint16_t: " << raw << "\n";
  std::cout << "0xff38 as int16_t:  " << static_cast<std::int16_t>(raw) << "\n";

  // It does not know it for odd sizes. A 4-bit -2 stored in a bigger type looks like +14.
  const std::uint16_t four_bits = 0xE;
  std::cout << "0xe as int16_t:     " << static_cast<std::int16_t>(four_bits) << "   (wrong)\n";
  std::cout << "0xe as 4 bits:      " << signed4(four_bits) << "\n";
}
```

`signed4` is the pencil rule in code. `pattern & 0x08` tests the sign bit, and 16 is 2 to the power of 4.

```text
pi@sentinel:~/course/code $ ./build/m04/twos_complement
4 bits   unsigned   signed
  0x0           0        0
  0x1           1        1
  0x7           7        7
  0x8           8       -8
  0x9           9       -7
  0xe          14       -2
  0xf          15       -1

0xff38 as uint16_t: 65336
0xff38 as int16_t:  -200
0xe as int16_t:     14   (wrong)
0xe as 4 bits:      -2
```

## See it in C++: one source, two answers

Now a trap that belongs to this board. You know three character types: `signed char` (−128 to 127), `unsigned char` (0 to 255) and plain `char`. You might expect plain `char` to be the signed one. **The C++ standard leaves that to the platform.**

> **Pi 4B limit:** On ARM Linux, and so on your Pi, plain `char` is **unsigned**. On an ordinary x86-64 PC it is **signed**. Code that treats received bytes as `char` can pass every test on your laptop and fail on the device.

This program reads two numbers from the same four bytes, first the careless way and then the careful way.

```cpp
// Lesson 3 — the same source gives different answers on a PC and on a Pi.
#include <cstdint>
#include <iostream>
#include <string>
#include <type_traits>

int main() {
  std::cout << "plain char here is " << (std::is_signed_v<char> ? "SIGNED" : "UNSIGNED") << "\n";

  // Four bytes, as if they came from a file: temperature ff 38, then sequence number 01 c8.
  const std::string received = "\xFF\x38\x01\xC8";
  std::cout << "byte ff kept in a char:      " << static_cast<int>(received[0]) << "\n\n";

  std::cout << "built from plain char\n";
  std::cout << "  temperature ff 38:         " << (received[0] << 8 | received[1]) << "\n";
  std::cout << "  sequence    01 c8:         " << (received[2] << 8 | received[3]) << "\n\n";

  // The cure: turn each char into a uint8_t first. Then every machine agrees.
  const auto byte = [&](std::size_t i) { return static_cast<std::uint8_t>(received[i]); };
  const auto temperature = static_cast<std::uint16_t>(byte(0) << 8 | byte(1));
  const auto sequence = static_cast<std::uint16_t>(byte(2) << 8 | byte(3));
  std::cout << "built from uint8_t\n";
  std::cout << "  temperature, as int16_t:   " << static_cast<std::int16_t>(temperature) << "\n";
  std::cout << "  sequence, as uint16_t:     " << sequence << "\n";
}
```

## Run it

Here is the same source file, compiled once for an x86-64 PC and once for aarch64, the Pi's processor type. The aarch64 build was run in an emulator, qemu, which executes the Pi's kind of instructions. Your Pi should print the second listing.

```text
On an x86-64 PC:
plain char here is SIGNED
byte ff kept in a char:      -1

built from plain char
  temperature ff 38:         -200
  sequence    01 c8:         -56

built from uint8_t
  temperature, as int16_t:   -200
  sequence, as uint16_t:     456
```

```text
On aarch64:
plain char here is UNSIGNED
byte ff kept in a char:      255

built from plain char
  temperature ff 38:         65336
  sequence    01 c8:         456

built from uint8_t
  temperature, as int16_t:   -200
  sequence, as uint16_t:     456
```

Look at the block "built from plain char". The PC gets the temperature right and the sequence number wrong. The Pi gets the sequence number right and the temperature wrong. **Neither machine is broken, and neither result is right by design.**

What happened on the PC? The low byte `c8` in a signed `char` is −56. Promotion to `int` keeps the value, so its upper 24 bits are all ones. The `|` then covers the `01` from the high byte with ones, and −56 is left. On the Pi, `ff` stays 255, so nothing makes the temperature negative.

The last block is the same on both machines, because each step says what it means:

- `static_cast<std::uint8_t>(…)`: "this is a byte, 0 to 255".
- `static_cast<std::uint16_t>(high << 8 | low)`: "these two bytes are one 16-bit pattern".
- `static_cast<std::int16_t>(…)`: "read that pattern as signed".

You can see both answers on the Pi alone. GCC has a switch for it:

```text
pi@sentinel:~/course/code $ g++ -std=c++20 -fsigned-char m04-bytes/demos/char_sign.cpp -o /tmp/pc_style
pi@sentinel:~/course/code $ /tmp/pc_style
```

That prints the PC listing. Use the switch to understand the problem, not to fix it. A program should not depend on a compiler option to be correct.

> **Common mistake:** Testing for "not plain text" with `if (c < 0)`. It works on a PC. On the Pi it is never true, and GCC there says so with `-Wextra`: "comparison is always false due to limited range of data type". The compiler found a real bug. Don't silence it.

> **Coming from C#:** A C# `char` is a 16-bit text unit and `byte` is always unsigned, so this problem does not exist. In C++, read `char` as "a piece of text" and use `std::uint8_t` for every byte that is a number.

The rule for the whole course is short: **binary data lives in `std::uint8_t`.** From the lab onwards, our library has a type for that, so that a `char` cannot slip in.

> **On the bench:** Run `char_sign` on the Pi and compare it with the second listing. If you have a Linux PC, run it there too. This is the first program in the course that is *supposed* to differ.

## Check yourself

1. What are the two bytes of −100 as a signed 16-bit number?

<details><summary>Answer</summary>65536 − 100 = 65436 = <code>0xff9c</code>, so the bytes are <code>ff 9c</code>.</details>

2. A 12-bit field contains `800`. What is its value, unsigned and signed?

<details><summary>Answer</summary>Unsigned it is 8 × 256 = 2048. The sign bit of a 12-bit number is bit 11, and it is 1. So the signed value is 2048 − 4096 = −2048.</details>

3. A colleague's parser works on a PC and gives 65336 for −200 on the Pi. What do you look for first?

<details><summary>Answer</summary>Plain <code>char</code> used for binary data. On the PC, the high byte was negative by itself and made the result negative by accident. On the Pi it is 255.</details>

## Recap

- In two's complement, a set top bit means: subtract 2 to the power of the width.
- C++ converts whole types for you. For odd widths you must extend the sign yourself.
- Plain `char` is unsigned on the Pi and signed on a PC. Use `std::uint8_t` for bytes.

You put `ff` before `38` because this lesson told you to. The next lesson asks who decides that order, and shows that the Pi itself does the opposite.
