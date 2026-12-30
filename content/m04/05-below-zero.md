# Below zero: two's complement

**Where we are.** Your sheet has a value for each of the first four bytes, except that nobody has told you yet how `01 2c` becomes one number. The porch report ends with `ff 38`. The sender says it is the temperature in hundredths of a degree, and that it is freezing outside. So far you have only numbers from zero upwards. This lesson finds the minus sign.

## A counter that runs backwards

A bit is 0 or 1. There is no third state for "minus". So people had to agree that some of the patterns mean negative numbers.

Think of a mechanical counter with four decimal wheels, showing `0000`. Turn it back by one, and it shows `9999`. If everybody agrees that `9999` means "one below zero", you have a negative number without a minus sign. And counting still works: one step forward from `9999` gives `0000`.

Computers do the same with bits. The agreement is called **two's complement**. With four bits:

```text
 pattern   unsigned   signed
 0111         7          7     largest positive
 0110         6          6
  ...
 0001         1          1
 0000         0          0
 1111        15         -1     one step back from zero
 1110        14         -2
  ...
 1000         8         -8     most negative
```

> **Key term — sign bit:** the top bit of a signed number. If it is 1, the number is negative.

Now bend that list into a ring, so that `1111` stands next to `0000`. The ring has one **seam**, a place where a single step makes the value jump. Without a sign it lies between `1111` and `0000`, where 15 is followed by 0. With a sign it lies on the opposite side, between `0111` and `1000`, where 7 is followed by −8.

```visual
file: two-readings.html
caption: Take one step back from 0000. Then choose "signed", and do it again from 0000.
text: The sixteen patterns of four bits stand on a ring, clockwise from 0000 at the top. 1000 is at the bottom, and 1111 stands directly to the left of 0000. Beside each pattern is its value, and a hand points to one of them. With two buttons you move the hand one pattern back or forward, and with two others you choose how the patterns are read.
  Unsigned: the values go from 0 at the top once round to 15. The seam lies between 1111 and 0000. One step back from 0000 crosses it, and the value jumps from 0 to 15.
  Signed: 0000 to 0111 still have the values 0 to 7. The patterns 1000 to 1111, whose top bit is 1, now have the values −8 to −1, always 16 less than before. The seam lies between 0111 and 1000, where the value jumps from 7 to −8. One step back from 0000 leads to 1111 again, but this time from 0 to −1, without a jump.
  When you change the reading, no pattern moves. Only the values beside them and the place of the seam change.
```

It is not a minus sign that you could wipe away. `1110` is −2, and without its top bit it is `0110`, which is 6. The sign bit changes what the whole pattern is worth.

## The rule for your pencil

**If the top bit is 0, read the number as usual. If it is 1, read it as usual, and then subtract 2 to the power of the number of bits.**

For four bits you subtract 16. So `1110` is 14 − 16 = −2.

For 16 bits you subtract 65,536. Take `ff 38`. The first byte is the more significant one, so the four hex digits are `ff38`. Each digit is worth 16 times the one to its right:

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

**On paper.** Write −2.00 °C under the last two bytes. Then go the other way: encode −1.00 °C, which is −100. For a negative number, *add* 65,536, and turn the result into hex by dividing by 16 again and again. The answer is in question 1.

## The pattern doesn't know its type

`ff38` is 65,336 **and** −200. The bits are the same. The type you read them with decides. So a format has to say "signed, 16 bits", and not only "16 bits".

C++ knows the rule for its own types. If the pattern is in a `std::uint16_t` called `raw`, then `static_cast<std::int16_t>(raw)` is the signed reading. The other direction works too: `static_cast<std::uint16_t>(-100)` is the pattern of −100.

It can't help with odd widths. Some sensors send 12 bits, and you will meet one in module 05. Its −1 is `fff`, twelve ones. A 16-bit variable has four more places above them. What belongs there?

```text
 the number, 12 bits        1111 1111 1111     -1

 WRONG: zeros above    0000 1111 1111 1111   4095
 RIGHT: ones above     1111 1111 1111 1111     -1
                       ^
                       the sign bit of the variable
```

If you store the twelve bits and do nothing else, you get the wrong row. The cast to `std::int16_t` looks at the top bit of the variable, finds 0, and reads a large positive number.

> **Key term — sign extension:** making a signed number wider without changing its value. If its sign bit is 1, all the new bits above it must become 1 as well.

You can copy the sign bit upwards, as the name says, or use the subtraction rule. Both give the same number. The rule needs only the width: for 12 bits, subtract 4096.

## Shifting a negative number

In lesson 3, zeros came in from the left. For a negative `int` that would be wrong: a 0 in the top place would make it positive. So `>>` copies the sign bit instead, and ones come in. The number stays negative, but it is always rounded **down**: `-200 >> 4` is −13. A division rounds toward zero: `-200 / 16` is −12. So for negative numbers `>>` is not the same as dividing.

To take a number apart into bytes, you want the pattern and not the value. Turn it into its unsigned pattern first, and shift that. Then the rule from lesson 3 holds again.

## See it in C++

`demos/twos_complement.cpp` does it for a width of four:

```cpp
// Negative numbers: one pattern of bits, two readings.
#include <cstdint>
#include <iomanip>
#include <iostream>

// Reads the lowest four bits as a signed number, as on paper: if the top bit is set, the
// pattern stands for 16 less than it seems.
int signed4(unsigned pattern) {
  const int value = static_cast<int>(pattern & 0x0F);
  return (pattern & 0x08) != 0 ? value - 16 : value;
}

int main() {
  std::cout << "4 bits   unsigned   signed\n";
  for (const unsigned p : {0x0u, 0x1u, 0x7u, 0x8u, 0x9u, 0xEu, 0xFu}) {
    std::cout << "  0x" << std::hex << p << std::dec << std::setw(12) << p << std::setw(9)
              << signed4(p) << "\n";
  }

  // The compiler knows this rule for whole types: 8, 16, 32 and 64 bits.
  const std::uint16_t raw = 0xFF38;
  std::cout << "\nff38 as uint16_t:  " << raw << "\n";
  std::cout << "ff38 as int16_t:   " << static_cast<std::int16_t>(raw) << "\n";

  // It does not know it for odd widths. In a larger type, the sign bit of four bits is not on top.
  const std::uint16_t four_bits = 0xE;
  std::cout << "e as int16_t:      " << static_cast<std::int16_t>(four_bits) << "   (wrong)\n";
  std::cout << "e as 4 bits:       " << signed4(four_bits) << "\n\n";

  // Shifting a negative number down copies its sign bit. That rounds down, and / rounds toward 0.
  const int hundredths = -200;
  std::cout << "-200 >> 4:         " << (hundredths >> 4) << "\n";
  std::cout << "-200 / 16:         " << hundredths / 16 << "\n";
  return 0;
}
```

- `signed4` is the pencil rule. The mask `0x0F` keeps the four bits, `0x08` tests the sign bit, and 16 is 2 to the power of 4.
- The mask comes first. Somebody may pass a larger number, and whatever stands above the field doesn't belong to it.
- `static_cast<std::int16_t>(four_bits)` compiles without a warning. The compiler can't know that you mean four bits only.

In the lab you write one function that does this for every width from 1 to 32.

## Run it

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

ff38 as uint16_t:  65336
ff38 as int16_t:   -200
e as int16_t:      14   (wrong)
e as 4 bits:       -2

-200 >> 4:         -13
-200 / 16:         -12
```

Look at `0x7` and `0x8`. They are neighbours as patterns, and as signed numbers they are 15 apart, the largest and the smallest. That is the seam of the signed ring.

> **Common mistake:** Testing a decoder only with warm days. A temperature above zero has a sign bit of 0, and both readings agree. The bug waits for the first frost. A decoder for signed numbers needs a negative test value, always.

> **Coming from C#:** The same system: `short`, `int` and `long` use two's complement too, and `unchecked((short)0xff38)` is −200. What may be new is that you have to think about widths that no type has.

> **Pi 4B limit:** The Pi has no analog inputs, so it can't measure a voltage. Every sensor in this course has to send its measurement as a number in bits, and the chip's maker chooses the width. That is why "any width" is worth a function of its own.

> **On the bench:** Your three LEDs can show signed numbers as well. With three bits, red is the sign bit. Which number do red, yellow and green show together, and which does red show alone? (All three: 7 − 8 = −1. Red alone: 4 − 8 = −4.)

## Check yourself

1. What are the two bytes of −100, as a signed 16-bit number?

<details><summary>Answer</summary>65536 − 100 = 65436 = <code>0xff9c</code>, so the bytes are <code>ff 9c</code>.</details>

2. A 12-bit field contains `800`. What is it, unsigned and signed?

<details><summary>Answer</summary>Unsigned it is 8 × 256 = 2048. The sign bit of a 12-bit number is bit 11, and it is 1. So the signed value is 2048 − 4096 = −2048.</details>

3. A signed number has a single bit. Which two values can it have?

<details><summary>Answer</summary>0 and −1. The only bit is the sign bit. The pattern 1 is 1 − 2 = −1. It sounds odd, and the lab tests it, because the rule has no exception.</details>

## Recap

- In two's complement, a sign bit of 1 means: subtract 2 to the power of the width. `>>` copies that bit, so shift the unsigned pattern when you want bytes.
- The bits don't say whether they are signed. The format has to.
- C++ converts whole types. For odd widths you extend the sign yourself.

You read `ff` as a number from 0 to 255 and got the sign from the rule. There is one type in C++ for which the Pi and your PC disagree about that very first step.
