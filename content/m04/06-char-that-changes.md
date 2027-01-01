# The char that has a sign on your PC

**Where we are.** Lesson 5 showed that the same bits can be read with a sign or without one, and that the type decides. You know three character types: `signed char`, `unsigned char` and plain `char`. For the third one the decision depends on the machine. Module 02 mentioned it in a box, with the byte 200. Now you know enough to see what it does to a message.

## A word that changes at the border

In England a "pint" is about 568 ml, in the USA about 473 ml. Both are right at home. The trouble begins when a recipe travels.

`char` is such a word. The C++ standard leaves it to the platform whether plain `char` has a sign:

| | `signed char` | `unsigned char` | plain `char` |
|---|---|---|---|
| on your Pi (ARM, Linux) | −128 to 127 | 0 to 255 | **0 to 255** |
| on an ordinary PC (x86-64) | −128 to 127 | 0 to 255 | **−128 to 127** |

For text this makes no difference: all the letters of plain English text lie between 0 and 127. For the other half of the bytes, `80` to `ff`, it makes all the difference.

> **Pi 4B limit:** Code that treats received bytes as plain `char` can pass every test on your laptop and fail on the device. You develop on the Pi in this course, so you will rarely be bitten. Code from the internet was usually tried on a PC.

## Asking the compiler about a type

You can ask which kind you have. `std::is_signed_v<char>` is a question about a **type**, and the compiler answers it while it compiles: `true` if the type has a sign, `false` if not. The type goes between the angle brackets. Such questions are called **type traits**. They are in `<type_traits>`, and the `_v` at the end stands for "value".

You need this one for the demo, to see where you are. A program that gets its bytes right never has to ask.

## See it in C++

`demos/char_sign.cpp` puts two numbers together from the same four bytes, first the careless way and then the careful one:

```cpp
// One source file, two answers: plain char has no sign on a Pi and has one on a PC.
#include <cstdint>
#include <iostream>
#include <string>
#include <type_traits>

int main() {
  std::cout << "plain char here is " << (std::is_signed_v<char> ? "SIGNED" : "UNSIGNED") << "\n";

  // Four bytes, as if they came from a file: temperature ff 38, then report number 01 c8.
  const std::string received = "\xFF\x38\x01\xC8";
  std::cout << "byte ff, kept in a char:   " << static_cast<int>(received[0]) << "\n\n";

  std::cout << "built from plain char\n";
  std::cout << "  temperature ff 38:       " << (received[0] << 8 | received[1]) << "\n";
  std::cout << "  report no.  01 c8:       " << (received[2] << 8 | received[3]) << "\n\n";

  // The cure: turn each char into a std::uint8_t first. Then every machine agrees.
  const auto byte = [&](std::size_t i) { return static_cast<std::uint8_t>(received[i]); };
  const auto temperature = static_cast<std::uint16_t>(byte(0) << 8 | byte(1));
  const auto number = static_cast<std::uint16_t>(byte(2) << 8 | byte(3));
  std::cout << "built from std::uint8_t\n";
  std::cout << "  temperature, as int16_t: " << static_cast<std::int16_t>(temperature) << "\n";
  std::cout << "  report number:           " << number << "\n";
  return 0;
}
```

- `"\xFF\x38\x01\xC8"` is a text of four characters, each given by its hex value.
- The careless way looks right: high byte times 256, plus the low one, as in lesson 3.
- In the careful way, each step says what it means. `static_cast<std::uint8_t>(…)`: "this is a byte, 0 to 255". `static_cast<std::uint16_t>(high << 8 | low)`: "these two bytes are one pattern of 16 bits". `static_cast<std::int16_t>(…)`: "read that pattern with a sign".

## Run it

On your Pi:

```text
pi@sentinel:~/course/code $ ./build/m04/char_sign
plain char here is UNSIGNED
byte ff, kept in a char:   255

built from plain char
  temperature ff 38:       65336
  report no.  01 c8:       456

built from std::uint8_t
  temperature, as int16_t: -200
  report number:           456
```

GCC has a switch that gives plain `char` a sign, as on a PC. So you can see the other answer without leaving your desk:

```text
pi@sentinel:~/course/code $ mkdir -p ~/bench
pi@sentinel:~/course/code $ g++ -std=c++20 -fsigned-char \
    m04-bytes/demos/char_sign.cpp -o ~/bench/pc_style
pi@sentinel:~/course/code $ ~/bench/pc_style
plain char here is SIGNED
byte ff, kept in a char:   -1

built from plain char
  temperature ff 38:       -200
  report no.  01 c8:       -56

built from std::uint8_t
  temperature, as int16_t: -200
  report number:           456
```

Compare the block "built from plain char":

| | Pi | PC style | Right |
|---|---|---|---|
| temperature `ff 38` | **65336** | −200 | −200 |
| report number `01 c8` | 456 | **−56** | 456 |

Each gets one number right and the other one wrong. Neither machine is broken, and where a result is right, it is right by accident.

What happened to `01 c8` in PC style? The low byte `c8` in a `char` with a sign is −56. Promotion to `int` (lesson 4) keeps the value, so the upper 24 bits are all ones. The `|` joins them with `01`, and ones win everywhere: −56 is left, and the high byte has disappeared.

And `ff 38` on the Pi? There `ff` is 255, a positive number. 255 × 256 + 56 = 65336. An `int` has plenty of room for that, so nothing ever makes it negative. The −200 needs somebody to say "these 16 bits have a sign", and the careless line never says it.

The last block is the same on both sides. That is the goal.

> **Common mistake:** `if (c < 0)` as a test for "not plain text". It works on a PC. On the Pi it is never true, and there `-Wextra` says so: `comparison is always false due to limited range of data type`. The compiler has found a real bug. Don't silence it.

> **Coming from C#:** A C# `char` is a unit of text with 16 bits, and `byte` never has a sign, so C# doesn't have this problem. In C++, read `char` as "a piece of text", and nothing else.

The rule for the whole course is short: **bytes that are numbers live in `std::uint8_t`.** In the lab you get a type name for a row of them, `ByteView`, and a function `as_bytes` that turns text into one. From then on, a plain `char` can't slip in unnoticed.

Use `-fsigned-char` to understand the problem, not to cure it. A program that is only right with a certain switch is wrong as soon as somebody else builds it.

> **On the bench:** In module 02, `maybe_number` kept the byte 200 in a `char` and printed 200. A PC, you read there, would normally print -56. This time you can compare the machines yourself, if you have a Linux PC with an Intel or AMD processor. Type these three lines on the PC: `scp pi@sentinel.local:course/code/m04-bytes/demos/char_sign.cpp .` copies the file from your Pi over SSH, into the folder you are in. `g++ -std=c++20 char_sign.cpp -o char_sign` compiles it without any switch. `./char_sign` runs it.

## Check yourself

1. A colleague's parser works on a PC, and on the Pi it gives 65336 where −200 is right. What do you look for first?

<details><summary>Answer</summary>Plain <code>char</code> used for binary data. On the PC the high byte was negative by itself, and made the result negative by accident. On the Pi it is 255.</details>

2. `const char c = static_cast<char>(0x41);` Does it matter for this byte whether `char` has a sign?

<details><summary>Answer</summary>No. <code>0x41</code> is 65, and its top bit is 0. Both readings agree from 0 to 127. That is why such bugs survive tests with plain text.</details>

3. Why does the careful version cast to `std::uint8_t`, and not to `int`?

<details><summary>Answer</summary>A cast to <code>int</code> keeps the value, and on a PC that value is already negative. The cast to <code>std::uint8_t</code> keeps the pattern and reads it without a sign: 0 to 255 everywhere.</details>

## Recap

- Plain `char` goes from 0 to 255 on the Pi, and from −128 to 127 on a PC.
- Careless code fails on both, in different places: the Pi loses the minus of a negative number, and the PC damages a positive one.
- Turn every received byte into a `std::uint8_t` before you calculate with it.

In all these programs you put the first byte on top and the second one below. Who says that this is the right order? Your Pi does it the other way round.
