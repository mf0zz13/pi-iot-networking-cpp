# One byte, three spellings: decimal, binary, hex

**Where we are.** In module 03, `FakeInput` sent a whole struct through a pipe and read it back. That was fine, because the same program wrote and read it. But what if the bytes come from another machine, built by other people? Then you need to know what each byte means, and in the end each bit. This module teaches you to read such bytes, to write them, and to distrust them.

## Before you start

Log in to the Pi, fetch what has changed in the course, and build this module:

```text
pi@sentinel:~ $ git -C ~/course pull
pi@sentinel:~ $ cd ~/course/code
pi@sentinel:~/course/code $ cmake -S m04-bytes -B build/m04
pi@sentinel:~/course/code $ cmake --build build/m04 -j2
```

All commands of the lessons run in `~/course/code`. You also need a sheet of paper and a pencil. That is meant seriously.

## Six bytes from a stranger

Imagine a small device on a porch. It measures the temperature and reports it. Such a device is called a **node**. One report from it looks like this:

```text
07 01 2c 8d ff 38
```

Inside are a node number, a report number, an alarm, a count of retries, three lamps and a temperature below zero. By the end of lesson 7 you will have decoded all of it **by hand**. Copy the six bytes to your sheet now, one per column, with room below. You add to that sheet in every lesson.

## A bit is a switch, a byte is eight of them

A **bit** has two states, 0 and 1. Your three LEDs are three bits that you can see. Give each LED a value, doubling from right to left:

```text
 LED        red     yellow   green
 GPIO       17      27       22
 worth      4       2        1

 value 5:   ON      off      ON      4 + 0 + 1 = 5
 value 6:   ON      ON       off     4 + 2 + 0 = 6
```

Three switches make 2 × 2 × 2 = 8 patterns, so three LEDs show the numbers 0 to 7. You know this way of counting from decimal, where the places are worth 1, 10, 100. In **binary** they are worth 1, 2, 4, 8 and so on.

> **Key term — byte:** eight bits handled as one unit. The places are worth 128, 64, 32, 16, 8, 4, 2, 1. A byte has 256 patterns, for the numbers 0 to 255.

Bits are numbered by their place, starting with **0 on the right**. Bit 0 is worth 1, bit 3 is worth 8, bit 7 is worth 128. Bit 7 is the **most significant** bit of a byte and bit 0 the **least significant**.

To turn a number into binary, go through the places from 128 downwards. Does the place fit into what is left? If yes, write 1 and subtract it. If not, write 0. Here is 44:

```text
place   128  64  32  16   8   4   2   1
fits?    no  no yes  no yes yes  no  no
bit       0   0   1   0   1   1   0   0
left     44  44  12  12   4   0   0   0
```

So 44 is `0010 1100`. To go back, add the places that have a 1: 32 + 8 + 4 = 44.

## Hex: one digit for four bits

Binary is exact, but nobody can read `1000110111111111` without losing count. Decimal is short, but it hides the bits: nothing about "141" tells you which switches are on.

**Hexadecimal**, or hex, solves both. It has sixteen digits, 0 to 9 and then a to f, and one hex digit stands for **exactly four bits**. So a byte is always two hex digits.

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

Don't learn the table by heart. Work out each group with 8-4-2-1: `1101` is 8 + 4 + 1 = 13, and that is `d`.

> **Key term — nibble:** half a byte, four bits, one hex digit. The left one is the high nibble, the right one the low nibble.

- **Hex to binary:** replace each digit by its four bits. `2c` becomes `0010 1100`.
- **Hex to decimal:** the left digit times 16, plus the right one. `2c` is 2 × 16 + 12 = 44.
- **Decimal to hex:** divide by 16. 141 ÷ 16 is 8, remainder 13. That gives `8d`.

In C++, hex numbers start with `0x`: `0x2c` and `44` are the same number, and the compiler makes the same program from both. Capital letters mean the same. In a list of bytes, people leave the `0x` away.

**On paper.** Write the binary form under each of your six bytes. Then write the decimal value of the first three. Do it before you read on.

## See it in C++

`demos/show_bits.cpp` uses the pencil method. Lesson 2 has a better one.

```cpp
// The same number written three ways: decimal, hex and binary.
//   show_bits                a small table
//   show_bits 0x2c 141 ...   your own numbers, 0 to 255; with 0x in front they are read as hex
#include <charconv>
#include <iomanip>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

// The pencil method: go through the places 128, 64, ... 1. Does it fit? Then subtract it.
std::string to_binary(unsigned value) {
  std::string text;
  for (unsigned place = 128; place > 0; place = place / 2) {
    if (value >= place) {
      text += '1';
      value = value - place;
    } else {
      text += '0';
    }
    if (place == 16) text += ' ';  // a gap, so that each half lines up with one hex digit
  }
  return text;
}

void show(unsigned value) {
  std::cout << std::dec << std::setw(7) << value << "   0x" << std::hex << std::setw(2)
            << std::setfill('0') << value << std::setfill(' ') << "   " << to_binary(value) << "\n";
}

std::optional<unsigned> parse_byte(std::string_view text) {
  int base = 10;
  if (text.starts_with("0x")) {
    text.remove_prefix(2);
    base = 16;
  }
  unsigned value = 0;
  const char* end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, value, base);
  if (result.ec != std::errc{} || result.ptr != end || value > 255) return std::nullopt;
  return value;
}

int main(int argc, char** argv) {
  std::cout << "decimal   hex    binary\n";
  if (argc == 1) {
    for (const unsigned value : {0u, 1u, 5u, 9u, 10u, 15u, 16u, 44u, 141u, 255u}) show(value);
    return 0;
  }
  for (int i = 1; i < argc; ++i) {
    const std::optional<unsigned> value = parse_byte(argv[i]);
    if (!value) {
      std::cerr << "show_bits: '" << argv[i] << "' is not a number from 0 to 255\n";
      return 1;
    }
    show(*value);
  }
  return 0;
}
```

- The loop in `to_binary` walks the places 128, 64, … 1. "Does it fit? Then subtract it" is what you did by hand.
- `std::hex` changes how the stream *prints* whole numbers. The number stays the same. The setting lasts until `std::dec` switches it back, so `show` begins with `std::dec`.
- `std::setw(2)` with `std::setfill('0')` prints 5 as `05`. The fill character lasts too, so it is set back to a space.
- `44u` is the number 44 as an `unsigned`. Without the `u`, a whole number in the code is an `int`, which has a sign. For bits we use `unsigned`. Lessons 4 and 5 show why.
- `std::from_chars` takes a fourth argument, the base. With 16 it reads hex digits. It doesn't know the `0x`, so `parse_byte` removes that first. `starts_with` asks how a view begins.

> **Common mistake:** Printing a `std::uint8_t` directly. To C++ it is a kind of character, so `std::cout << b` prints the letter `A` when b is 65. Write `int{b}` to print the number. All demos of this module do.

> **Coming from C#:** C# prints a `byte` as a number, and `b.ToString("X2")` gives two hex digits. C++ streams treat the same type as a character. If your output looks like rubbish, think of this first.

## Run it

```text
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

Look at 15 and 16. Fifteen fills the low nibble, and sixteen starts the high one. Now let the program check your sheet:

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

> **Pi 4B limit:** The board has no display, but three LEDs show a number from 0 to 7. All three together take about 11 mA from the pins, well below the limit of 50. So the value 7 is as safe as the value 1.

**No board in front of you?** Skip the `gpioset` steps here and in lessons 2 and 3. `gpioset` switches real pins, and `NK_SIM=1` doesn't change that. Write down which LEDs would be on. Step 3 of the tutorial counts from 0 to 7 in simulation, and there you can check your answers.

> **On the bench:** Show 5 on the LEDs without a program of your own. `gpioset` takes several pins at once: `gpioset -c gpiochip0 17=1 27=0 22=1`. Red and green light up, 4 + 1. Press Ctrl-C, and do the same for 3 and 6. At the end, switch all three off: `gpioset -c gpiochip0 -t 0 17=0 27=0 22=0`.

## Check yourself

1. What are `0xa0` and `0x0f` in decimal and in binary?

<details><summary>Answer</summary><code>0xa0</code> is 10 × 16 + 0 = 160, or <code>1010 0000</code>. <code>0x0f</code> is 15, or <code>0000 1111</code>.</details>

2. Which LEDs are on for the value 3? Why can't they show 8?

<details><summary>Answer</summary>Yellow and green, 2 + 1. The number 8 needs a fourth place, and you have three switches. Their largest value is 4 + 2 + 1 = 7.</details>

3. A program prints three bytes as `01 7 2c`. What is wrong with that?

<details><summary>Answer</summary>A byte is always two hex digits, so the second one should be <code>07</code>. With a digit missing, you can no longer count positions, or tell where a byte ends once the spaces are gone.</details>

## Recap

- A byte is eight bits, worth 128 down to 1. It holds 0 to 255.
- One hex digit is four bits, and two hex digits are one byte.
- Decimal, binary and hex are spellings. The number in memory is the same.

You can now see the eight switches inside `8d`. Next you put your finger on one of them, and leave the other seven alone.
