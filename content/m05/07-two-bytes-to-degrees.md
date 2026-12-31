# Two bytes to degrees

**Where we are.** Lesson 6 brought two bytes from the sensor to your screen, in one transaction. Module 04 promised you a real sensor with a number of 12 bits. Here it is. You decode it with the pencil first, and then in C++, also for temperatures that your room will never have.

## Counting lines on a thermometer

Imagine a glass thermometer with sixteen thin lines from one degree to the next. You count lines, and not degrees. At 373 lines above zero you divide by 16, and have the degrees.

The TMP102 does exactly that. One step is 1/16 of a degree, 0.0625 °C. The chip counts steps, and sends the count.

The count has 12 bits, and bytes come in eights. So the chip sends two bytes, and puts the count into the **upper** 12 bits. The lowest four are empty:

```text
        first byte               second byte
 +-------------------------+-------------------------+
 | 11 10  9  8  7  6  5  4 |  3  2  1  0  -  -  -  - |
 +-------------------------+-------------------------+
   ^
   sign bit                         -  always 0
```

## Three steps with the pencil

Two examples to calculate with. They are made up, and no measurements from our bench. First `17 50`, as on a warm desk:

```text
 1. join           17 50   ->  1750
 2. drop 4 bits    1750    ->  175  = 1*256 + 7*16 + 5 = 373
 3. divide by 16   373/16  =   23.3125 degrees
```

Then `f8 a0`, as on a frosty night:

```text
 1. join           f8 a0   ->  f8a0
 2. drop 4 bits    f8a0    ->  f8a  = 15*256+8*16+10 = 3978
    top bit is 1:  3978 - 4096 = -118
 3. divide by 16   -118/16 =   -7.375 degrees
```

The extra line is the rule from module 04, lesson 5: if the top bit is 1, subtract 2 to the power of the width. The number is **12** bits wide, so its top bit is bit 11, and you subtract 4096.

Dropping four bits is easy in hex: four bits are one digit. `1750` becomes `175`.

**On paper.** Decode `19 00`, `00 10` and `ff f0`. The program below has the answers. Then your own two bytes from `raw_registers`.

## Why the first byte alone is nearly enough

Dividing by 16 moves no bit. It puts a point in front of the last four: `0001 0111 . 0101`. What stands before the point is the first byte, and the four bits of the fraction stand alone in the second. So the first byte by itself is the temperature in whole degrees, as a signed number of 8 bits, **rounded down**. `17` is 23.

Below zero, "rounded down" means towards the cold. Put `f8 a0` together from its two parts:

```text
 first byte   f8   248 - 256  =  -8
 fraction     a    10/16      =  +0.625
 together          -8 + 0.625 =  -7.375
```

The minus sign belongs to the first byte alone. The fraction only ever *adds*, so it makes the number warmer. Now go back, from −7.375 to a whole number:

| How | Result | As a byte |
|---|---|---|
| round down, towards the cold | −8 | `f8`, the first byte |
| cut off the .375, towards zero | −7 | `f9`, a byte that the chip never sent |

Only rounding down gives the first byte. Above zero you don't notice: 23.3125 becomes 23 both ways.

That is a quick test at the bench. Read the first byte of a dump, and you know the room.

```visual
file: point-in-the-bits.html
caption: Go through 17 50, then through f8 a0. Watch the top bit in step 3, and in step 4 what stands on each side of the point.
text: Two bytes are shown as 16 cards with one bit each, and fields show what you calculate from them. Both pairs are made-up examples, and the picture is marked as a simulation. You choose between 17 50, above zero, and f8 a0, below zero. The lowest four bits are the empty ones, and they are marked. There are four steps: the three from the paper, with the sign as a step of its own.
  17 50 is 0001 0111 0101 0000. Step 1, join: the two bytes become one row, 1750.
  Step 2, drop 4 bits: the row moves four places to the right, and the four empty bits fall off. What is left is 0001 0111 0101, in hex 175, and that is 373.
  Step 3, the sign: the top bit is 0, so it stays at 373 steps.
  Step 4, divide by 16: a point goes in front of the last four bits, 0001 0111 . 0101. Before it are the whole degrees, 23, the first byte. Behind it is the fraction, 5 sixteenths, or +0.3125. Together that is 23.3125 degrees.
  f8 a0 is 1111 1000 1010 0000. After steps 1 and 2 the bits are 1111 1000 1010, in hex f8a, and that is 3978.
  Step 3: the top bit is 1, so you subtract 4096 and get −118 steps.
  Step 4: the point goes to the same place, 1111 1000 . 1010. Before it are the whole degrees, −8, the first byte. Behind it is the fraction, 10 sixteenths, or +0.625. Together that is −7.375 degrees. So −7.375 rounds down to −8, the first byte, and not to −7.
```

## The cast that comes too late

C++ knows signed numbers of 16 bits. Can't `static_cast<std::int16_t>` find the minus sign? Not after step 2:

```text
 f8a0   =  1111 1000 1010 0000     bit 15 is 1: negative
 0f8a   =  0000 1111 1000 1010     bit 15 is 0: positive!
```

A 16-bit type looks for its sign in bit 15. The shift has moved our sign bit down to bit 11, and a 0 has taken its place, whatever the two bytes were. So the cast returns what you gave it. `175` stays 373, which happens to be right. `f8a` stays 3978, and should be −118. C++ has signed types of 8, 16 and 32 bits, and none of 12. Somebody has to say where the sign sits, and you wrote the tool for that yourself: `sign_extend(value, 12)`. The 12 means: the top bit is number 11.

> **Common mistake:** Forgetting the sign altogether. The program works all summer, passes every test on your desk, and on the first cold night it reports `f8 a0` as 248.625 °C. You can't find this bug by looking at the thermometer in your room. You find it with bytes that you make up.

## See it in C++

`demos/decode.cpp` does it step by step, without the library, so that you can compare each column with your sheet:

```cpp
// Decodes the TMP102's two bytes, step by step, as with a pencil.
//   decode           a table, also for temperatures that your room never has
//   decode 17 50     your own two bytes, in hex
#include <charconv>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <optional>
#include <string_view>

void explain(std::uint8_t first, std::uint8_t second) {
  const int joined = first << 8 | second;                   // high byte first
  const int count = joined >> 4;                            // the number sits in the upper 12 bits
  const int steps = count >= 2048 ? count - 4096 : count;   // bit 11 is the sign bit

  std::cout << std::hex << std::setfill('0') << std::setw(2) << int{first} << " " << std::setw(2)
            << int{second} << "   " << std::setw(3) << count << std::dec << std::setfill(' ')
            << std::setw(7) << count << std::setw(8) << steps << std::setw(12) << steps / 16.0
            << std::setw(15) << count / 16.0 << "\n";
}

std::optional<std::uint8_t> parse_hex(std::string_view text) {
  std::uint8_t value = 0;
  const char* const end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, value, 16);
  if (result.ec != std::errc{} || result.ptr != end) return std::nullopt;
  return value;
}

int main(int argc, char** argv) {
  std::optional<std::uint8_t> first, second;
  if (argc == 3) {
    first = parse_hex(argv[1]);
    second = parse_hex(argv[2]);
  }
  if (argc != 1 && !(first && second)) {
    std::cerr << "usage: decode [BYTE BYTE]     two bytes in hex, such as 17 50\n";
    return 2;
  }

  std::cout << "bytes   >>4  count   steps   degrees C   sign ignored\n";
  if (first && second) {
    explain(*first, *second);
    return 0;
  }
  explain(0x17, 0x50);
  explain(0x19, 0x00);
  explain(0x00, 0x10);
  explain(0x00, 0x00);
  explain(0xFF, 0xF0);
  explain(0xF8, 0xA0);
  explain(0xF6, 0x00);
}
```

- `first << 8 | second` is step 1, high byte first, as in module 04.
- `joined >> 4` is step 2. `count` is what you get when you read the 12 bits as an ordinary number.
- `count >= 2048` asks whether bit 11 is set, because 2048 is 2 to the power of 11.
- `steps / 16.0` is step 3. The `.0` matters: `steps / 16` would be a division of whole numbers, and throw the fraction away: `-118 / 16` is −7 in C++.
- The last column leaves out the sign on purpose.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m05/decode
bytes   >>4  count   steps   degrees C   sign ignored
17 50   175    373     373     23.3125        23.3125
19 00   190    400     400          25             25
00 10   001      1       1      0.0625         0.0625
00 00   000      0       0           0              0
ff f0   fff   4095      -1     -0.0625        255.938
f8 a0   f8a   3978    -118      -7.375        248.625
f6 00   f60   3936    -160         -10            246
```

Compare the last two columns. They agree on every line of a warm day, and on no line below zero.

Now your own bytes. This is question 1 from below:

```text
pi@sentinel:~/course/code $ ./build/m05/decode e7 80
bytes   >>4  count   steps   degrees C   sign ignored
e7 80   e78   3704    -392       -24.5          231.5
```

## Two answers that look like weather

Some bytes decode well, and are perhaps no measurement at all:

| Bytes | Decode to | What they are |
|---|---|---|
| `ff f0` | −0.0625 °C | a proper answer: a little below zero |
| `ff ff` | −0.0625 °C | no proper answer: the lowest four bits must be 0. Our pretend chip says this for a register that it doesn't have (lesson 5) |
| `00 00` | 0 °C | a proper answer at 0 °C. But the chip says the same right after power-up, before its first measurement |

−0.0625 °C is a perfectly believable winter temperature. **The number can't tell you that something is wrong.** And the decoding doesn't check it for you: it drops the lowest four bits without a look.

A missing chip is not in this table, because it sends no bytes. Its silence is noticed in the ninth tick of the address, the kernel reports an error, and there is nothing to decode (lesson 6). That is why your program must never turn such an error into a number.

The last line of the table lasts only for a small part of a second after power-up. Linux needs far longer to start, so you won't see it on your board. If you ever switch a sensor on while the Pi is running, wait a moment before you believe it.

> **Pi 4B limit:** The `char` of the Pi has no sign (module 04, lesson 6). If you kept these two bytes in plain `char`s, the program would give other results on a PC than here. `std::uint8_t` is the same everywhere.

> **On the bench:** Run `raw_registers`, decode the two bytes on paper, and then with `./build/m05/decode` and your bytes behind it. All three should agree. Then look at an ordinary room thermometer. A degree or two of difference is no reason to doubt your decoding. Two hundred is.

## Check yourself

1. Decode `e7 80` on paper. Which whole number is the first byte alone?

<details><summary>Answer</summary><code>e78</code> is 14 × 256 + 7 × 16 + 8 = 3704. The top bit is 1: 3704 − 4096 = −392. Divided by 16 that is −24.5 °C. The first byte alone is 231 − 256 = −25, and the second adds 0.5. For −24 you would have to cut off the fraction, not round down.</details>

2. A colleague forgets to drop the four bits, and divides the joined number by 16. What do they get for `19 00`?

<details><summary>Answer</summary><code>1900</code> is 6400, and 6400 / 16 = 400 °C. That is 16 times too much, because four bits are worth a factor of 16.</details>

3. The first byte of a dump is `ff`, and the second is unreadable. What do you know about the temperature?

<details><summary>Answer</summary><code>ff</code> is −1, and the fraction can only add to it. So the temperature lies between −1 °C and −0.0625 °C. If the second byte was <code>ff</code> as well, it was no proper answer, because its lowest four bits must be 0.</details>

## Recap

- Join the bytes, drop four bits, mind the sign of 12 bits, divide by 16.
- The first byte alone is the temperature rounded down. The second only adds to it, below zero too: −8 + 0.625 is −7.375.
- A cast to 16 bits finds the sign only before the shift.
- `ff ff` and `00 00` decode to believable temperatures. A missing chip has to be noticed on the bus, because no number shows it.

You can now read *this* sensor. The rest of your program shouldn't have to know which one it is.
