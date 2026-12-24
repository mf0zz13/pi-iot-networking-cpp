# One byte, three spellings: decimal, binary and hex

**Where we are.** In module 01 you read files as bytes, and in module 03 you switched single LEDs on and off. In both cases a byte or a pin was one simple thing. From here on, devices send you strings of bytes in which every bit can matter, and you need to be able to look at them and see what is there.

## Six bytes from a stranger

Imagine a small device on a porch. It measures the temperature and reports it. A device like this is called a **node**. One report from it looks like this:

```text
07 01 2c 8d ff 38
```

Inside are a node number, a report number, an alarm flag, a retry count, three lamp states and a temperature below zero. You will decode all of it **with a pencil** by the end of lesson 4, before any C++ does it for you. Copy the six bytes to a sheet of paper now, one per column. You add to that sheet in every lesson.

## A bit is a switch, a byte is eight of them

A **bit** has two states, 0 and 1. Your three LEDs are three bits you can see. Give each LED a value, doubling from right to left:

```text
 LED      red     yellow   green
 GPIO     17      27       22
 worth    4       2        1

 value 5: ON      off      ON      4 + 0 + 1 = 5
 value 6: ON      ON       off     4 + 2 + 0 = 6
```

Three switches make 2 × 2 × 2 = 8 patterns, so three LEDs show the numbers 0 to 7. This is ordinary place value. In decimal the places are worth 1, 10, 100. In **binary** they are worth 1, 2, 4, 8 and so on.

> **Key term — byte:** eight bits handled as one unit. The places are worth 128, 64, 32, 16, 8, 4, 2, 1. A byte has 256 patterns, so it can hold 0 to 255.

Bits are numbered by their place, starting from **0 on the right**. Bit 0 is worth 1, bit 3 is worth 8, bit 7 is worth 128. Bit 7 is called the **most significant** bit and bit 0 the **least significant**, because they change the value most and least.

### From decimal to binary, by hand

Go through the places from 128 downwards. Does the place fit in what is left? If yes, write 1 and subtract it. If not, write 0. Here is 44:

```text
place   128  64  32  16   8   4   2   1
fits?    no  no yes  no yes yes  no  no
bit       0   0   1   0   1   1   0   0
left     44  44  12  12   4   0   0   0
```

So 44 is `0010 1100`. To go back, add the places that have a 1: 32 + 8 + 4 = 44.

## Hex: one digit for four bits

Binary is exact, but nobody can read `1000110111111111` without losing count. Decimal is short, but it hides the bits: nothing about "141" tells you which switches are on.

**Hexadecimal**, or hex, solves both problems. It has sixteen digits, 0 to 9 and then a to f, and one hex digit stands for **exactly four bits**. So a byte is always exactly two hex digits.

| Bits | Hex | Decimal | | Bits | Hex | Decimal |
|---|---|---|---|---|---|---|
| 0000 | 0 | 0 | | 1000 | 8 | 8 |
| 0001 | 1 | 1 | | 1001 | 9 | 9 |
| 0010 | 2 | 2 | | 1010 | a | 10 |
| 0011 | 3 | 3 | | 1011 | b | 11 |
| 0100 | 4 | 4 | | 1100 | c | 12 |
| 0101 | 5 | 5 | | 1101 | d | 13 |
| 0110 | 6 | 6 | | 1110 | e | 14 |
| 0111 | 7 | 7 | | 1111 | f | 15 |

You don't have to learn the table by heart. Work out each group of four with 8-4-2-1: `1101` is 8 + 4 + 1 = 13, which is `d`.

> **Key term — nibble:** half a byte, four bits, one hex digit. The left one is the high nibble, the right one the low nibble.

Now the conversions are short:

- **Hex to binary:** replace each digit by its four bits. `2c` becomes `0010 1100`.
- **Hex to decimal:** left digit × 16, plus right digit. `2c` is 2 × 16 + 12 = 44.
- **Decimal to hex:** divide by 16. 141 ÷ 16 is 8, remainder 13. That gives `8d`.

In C++ you write hex with the prefix `0x`: `0x2c` and `44` are the same number, and the compiler makes the same program from both. Upper and lower case mean the same. In a list of bytes like the one above, people leave out the `0x`.

**On paper.** Write the binary form under each of the six bytes on your sheet. Then write the decimal value of bytes 0, 1 and 2. Do it before you read on.

## See it in C++

This demo uses the pencil method from above. It is not the shortest way to do it; lesson 2 has a better one.

```cpp
// Lesson 1 — the same number written three ways: decimal, hex and binary.
#include <iomanip>
#include <iostream>
#include <string>

// Eight characters of '0' and '1', with a gap in the middle so that each group of four
// lines up with one hex digit.
std::string to_binary(unsigned value) {
  std::string text;
  for (unsigned place = 128; place > 0; place = place / 2) {
    if (value >= place) {
      text += '1';
      value = value - place;
    } else {
      text += '0';
    }
    if (place == 16) text += ' ';
  }
  return text;
}

void show(unsigned value) {
  std::cout << std::setw(7) << std::dec << value
            << "   0x" << std::hex << std::setw(2) << std::setfill('0') << value
            << std::setfill(' ') << "   " << to_binary(value) << "\n";
}

int main(int argc, char** argv) {
  std::cout << "decimal   hex    binary\n";
  if (argc == 1) {
    for (unsigned value : {0u, 1u, 5u, 9u, 10u, 15u, 16u, 44u, 141u, 255u}) show(value);
    return 0;
  }
  for (int i = 1; i < argc; ++i) {
    // Base 0 means: decide from the text. "0x2c" is hex, "44" is decimal.
    const unsigned long value = std::stoul(argv[i], nullptr, 0);
    if (value > 255) {
      std::cerr << argv[i] << " does not fit in one byte (0..255)\n";
      return 1;
    }
    show(static_cast<unsigned>(value));
  }
}
```

The lines that matter:

- **The loop in `to_binary`** walks the places 128, 64, … 1. "Does it fit? Then subtract" is the same step you did by hand.
- **`std::hex`** changes how the stream *prints* whole numbers. The number does not change. The setting stays on until `std::dec` switches it back, which is why `show` starts with `std::dec`.
- **`std::setw(2)` with `std::setfill('0')`** gives the leading zero, so that 5 appears as `05`. A byte written with one digit is easy to misread in a long list.
- **`std::stoul(text, nullptr, 0)`** reads a number from text. The last argument is the base, and 0 means "decide from the text": `0x2c` is hex, `44` is decimal. One trap comes with it. A leading zero without the `x` means base 8, so `010` is read as 8. Always type the `0x`.

> **Common mistake:** Printing a `std::uint8_t` directly. In C++ it is a kind of `unsigned char`, so `std::cout << b` with the value 65 prints the letter `A`, not `65`. Write `int{b}` to print the number. The demos in this module do this everywhere.

> **Coming from C#:** C# prints a `byte` as a number, and `b.ToString("X2")` gives two hex digits. C++ streams treat the same type as a character. That one difference explains most "my output is garbage" moments in this module.

## Run it

```text
pi@sentinel:~/course/code $ cmake -S m04-bytes -B build/m04
pi@sentinel:~/course/code $ cmake --build build/m04 -j2
pi@sentinel:~/course/code $ ./build/m04/show_bits
decimal   hex    binary
      0   0x00   0000 0000
      1   0x01   0000 0001
      5   0x05   0000 0101
      9   0x09   0000 1001
     10   0x0a   0000 1010
     15   0x0f   0000 1111
     16   0x10   0001 0000
     44   0x2c   0010 1100
    141   0x8d   1000 1101
    255   0xff   1111 1111
```

Look at 15 and 16. Fifteen fills the low nibble, and sixteen starts the high one. Now let it check your sheet:

```text
pi@sentinel:~/course/code $ ./build/m04/show_bits 0x07 0x01 0x2c 0x8d 0xff 0x38
decimal   hex    binary
      7   0x07   0000 0111
      1   0x01   0000 0001
     44   0x2c   0010 1100
    141   0x8d   1000 1101
    255   0xff   1111 1111
     56   0x38   0011 1000
```

> **On the bench:** Show 5 on the LEDs from module 03 without writing a program. You know `gpioset` from module 03, and it takes several pins at once: `gpioset -c gpiochip0 17=1 27=0 22=1`. Red and green light up, 4 + 1. Press Ctrl-C to let go of the pins. Then show 3 and 6. Your user `pi` is in the `gpio` group, so no `sudo` is needed.

## Check yourself

1. What are `0xA0` and `0x0F` in decimal and in binary?

<details><summary>Answer</summary><code>0xA0</code> is 10 × 16 + 0 = 160, or <code>1010 0000</code>. <code>0x0F</code> is 15, or <code>0000 1111</code>.</details>

2. Which LEDs are on for the value 3? Why can't the three LEDs show 8?

<details><summary>Answer</summary>Yellow and green, 2 + 1. The number 8 needs a fourth place, and you have only three switches. Their largest value is 4 + 2 + 1 = 7.</details>

3. A program prints three bytes in hex as `01 7 2c`. What is wrong with that?

<details><summary>Answer</summary>The leading zero is missing. A byte is always two hex digits, so this one should be <code>07</code>. With digits missing you can no longer count positions safely, or tell where one byte ends if the spaces go.</details>

## Recap

- A byte is eight bits, worth 128 down to 1, and holds 0 to 255.
- One hex digit is exactly four bits, so two hex digits are exactly one byte.
- Decimal, hex and binary are spellings. The number in memory is the same.

You can now see the bits in `8d`. The next lesson pulls out the ones you want and leaves the rest alone.
