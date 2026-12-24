# Two bytes to degrees: decoding the TMP102

**Where we are.** Lesson 3 brought `17 50` from the sensor to your screen. In module 04 you learned masks, shifts and sign extension, and it promised you a real 12-bit sensor. Here it is. This lesson turns the two bytes into degrees, first with a pencil, and then for temperatures that your room will never have.

## Counting in sixteenths

Imagine a thermometer that has sixteen thin lines between one degree and the next. You count lines, not degrees. If you count 373 lines above zero, you divide by 16 to get degrees.

The TMP102 does exactly that. One step is 1/16 of a degree, which is 0.0625 °C. The chip counts steps and sends the count.

The count has 12 bits, but bytes come in eights. So the chip sends two bytes and puts the count into the **upper** 12 bits. The four lowest bits are empty:

```text
        first byte               second byte
 +-------------------------+-------------------------+
 | 11 10  9  8  7  6  5  4 |  3  2  1  0  -  -  -  - |
 +-------------------------+-------------------------+
   ^
   sign bit                              - = always 0
```

This layout has a pleasant side effect. The four fraction bits sit alone in the second byte, so **the first byte by itself is the temperature in whole degrees**, as a signed 8-bit number, rounded down. `17` is 23. The fraction bits only ever *add* something, below zero too: `f6` alone is −10, and `f6 80` is −10 + 0.5 = −9.5.

## Three steps on paper

Take `17 50`:

```text
 1. join        17 50   ->  0x1750
 2. shift >> 4          ->  0x175  = 1*256 + 7*16 + 5 = 373
 3. steps / 16          ->  373 / 16 = 23.3125 C
```

And a freezing one, `f6 00`:

```text
 1. join        f6 00   ->  0xf600
 2. shift >> 4          ->  0xf60  = 3936
    bit 11 is set, so   ->  3936 - 4096 = -160
 3. steps / 16          ->  -160 / 16 = -10 C
```

The extra line, "bit 11 is set", is sign extension from module 04. If the top bit of a number is set, subtract 2 to the power of its width. Our number is **12** bits wide, so its top bit is bit 11, and you subtract 4096.

Can't C++ do this with a cast to `std::int16_t`? Not after the shift. A 16-bit type looks for the sign in bit 15. The shift has moved `0xf600` down to `0x0f60`, and there bit 15 is 0. So the cast sees a positive number and returns 3936.

**On paper.** Decode `19 00`, `00 10` and `ff f0`. The program below has the answers.

> **Common mistake:** Forgetting the sign. The code works all summer, passes every test on your desk, and reports 246 °C on the first cold night. You can't find this bug by looking at the thermometer in your room.

## A chip made of memory

That leads to a question. How do you test −10 °C without a freezer? You don't need the sensor to be cold. You need the *bytes* that a cold sensor would send. So let your program play the chip.

A chip is a table from register number to bytes. C++ has a container for tables, `std::map`, from `<map>`. It connects **keys** with **values**. Here is all you need for this module:

| Code | Meaning |
|---|---|
| `std::map<std::uint8_t, Bytes> registers;` | a table: the key is a register number, the value is some bytes |
| `registers[0x00] = value;` | store under this key; replaces an old value |
| `auto found = registers.find(0x00);` | look a key up without changing anything |
| `found == registers.end()` | true if the key is not there |
| `found->first`, `found->second` | the key and the value that were found |

`find` returns an iterator, a position in the table. `end()` is the position behind the last entry and means "not found".

> **Coming from C#:** This is C#'s `Dictionary`, with one trap. Reading `registers[key]` for a missing key does not throw in C++. It **creates** an entry with an empty value and returns that. Use `find` when you only want to look.

What should the pretend chip answer for a register that it doesn't have? Remember lesson 1: a wire that nobody pulls low is high. Bytes that nobody sends arrive as `ff`. A good stand-in behaves like the real wire, so ours returns `ff ff`.

## See it in C++

```cpp
// Lesson 4 — decode the TMP102's two bytes, for temperatures your room will never have.
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <map>
#include <vector>

// A chip made of memory: register number -> the bytes stored in it.
class PretendChip {
 public:
  void set(std::uint8_t reg, std::vector<std::uint8_t> value) { registers_[reg] = value; }

  std::vector<std::uint8_t> read(std::uint8_t reg) const {
    const auto found = registers_.find(reg);
    if (found == registers_.end()) return {0xFF, 0xFF};   // nobody pulls the wire low: all ones
    return found->second;
  }

 private:
  std::map<std::uint8_t, std::vector<std::uint8_t>> registers_;
};

void explain(const std::vector<std::uint8_t>& two) {
  const int joined = two[0] << 8 | two[1];   // high byte first
  const int steps = joined >> 4;             // the number sits in the upper 12 bits
  const int value = steps >= 2048 ? steps - 4096 : steps;   // bit 11 is the sign bit

  std::cout << std::hex << std::setfill('0') << std::setw(2) << int{two[0]} << " " << std::setw(2)
            << int{two[1]} << "   " << std::setw(3) << steps << std::dec << std::setfill(' ')
            << std::setw(8) << steps << std::setw(8) << value << std::setw(12) << value * 0.0625
            << std::setw(14) << steps * 0.0625 << "\n";
}

int main() {
  PretendChip chip;
  std::cout << "bytes   >>4  as read  signed   degrees C  sign ignored\n";
  const std::vector<std::vector<std::uint8_t>> samples = {
      {0x17, 0x50}, {0x19, 0x00}, {0x00, 0x10}, {0x00, 0x00}, {0xFF, 0xF0}, {0xF6, 0x00}};
  for (const std::vector<std::uint8_t>& sample : samples) {
    chip.set(0x00, sample);
    explain(chip.read(0x00));
  }
  std::cout << "a register that does not exist:\n";
  explain(chip.read(0x09));
}
```

- **`two[0] << 8 | two[1]`** is step 1, big-endian as in module 04.
- **`steps >= 2048`** asks whether bit 11 is set, because 2048 is 2 to the power of 11. The next part subtracts 4096. You have written a general version of this yourself: `sign_extend` in `nk/bytes.hpp`. In the lab, use that one.
- **`value * 0.0625`** is step 3. The result is a `double`. An integer division, `value / 16`, would throw the fraction away.
- **`registers_.find(reg)`** and the test against `end()` decide between "here it is" and "nobody sends anything".

## Run it

```text
pi@sentinel:~/course/code $ ./build/m05/pretend_chip
bytes   >>4  as read  signed   degrees C  sign ignored
17 50   175     373     373     23.3125       23.3125
19 00   190     400     400          25            25
00 10   001       1       1      0.0625        0.0625
00 00   000       0       0           0             0
ff f0   fff    4095      -1     -0.0625       255.938
f6 00   f60    3936    -160         -10           246
a register that does not exist:
ff ff   fff    4095      -1     -0.0625       255.938
```

Compare the last two columns. They agree on every warm line and disagree on every cold one.

Now the last line. A missing register decodes to −0.0625 °C, a perfectly believable winter temperature. **The numbers can't tell you that something is wrong.** This is why a silent chip must become an error on the bus, long before anybody decodes anything.

`00 00` is suspicious too. After power-up, the temperature register holds 0 until the first measurement is ready, a small fraction of a second later. On your bench that can't happen, because Linux needs much longer to start than the sensor. If a chip gets its power at the moment you ask, wait a little and ask again.

## Fine steps are not the truth

The chip gives you four decimal places. Do you know the temperature to four decimal places? No.

> **Key term — resolution and accuracy:** resolution is the smallest step a sensor can show, here 0.0625 °C. Accuracy is how far the number may be from the truth, for the TMP102 typically half a degree, and up to 2 degrees in the worst case at everyday temperatures.

| | Good for | Not good for |
|---|---|---|
| fine resolution | "it has risen by 0.3 degrees since noon" | "it is 23.31 degrees" |
| good accuracy | comparing two different sensors | |

The error of one sensor changes slowly, so it hardly disturbs a *comparison with itself*. That idea shapes the tutorial: the LED thermometer shows how far the temperature has moved since you started, not whether it is above 25 °C. The breakout's position matters more than the last digit, because the chip measures itself, warmed by the board, the air and your fingers.

> **On the bench:** Run `raw_registers` from lesson 3 and decode the two bytes with your pencil, in three steps. Then ask a normal room thermometer. A difference of a degree is no reason to doubt your decoding. A difference of 200 is.

## Check yourself

1. Decode <code>e7 00</code>.

<details><summary>Answer</summary>0xe70 = 3696. Bit 11 is set: 3696 − 4096 = −400. Divided by 16 that is −25 °C.</details>

2. A colleague forgot the shift by 4 and multiplies the joined 16 bits by 0.0625. What do they get for <code>19 00</code>?

<details><summary>Answer</summary>0x1900 = 6400, times 0.0625 is 400 °C. That is 16 times too much, because the four empty bits are worth a factor of 16.</details>

3. A map has no entry for register 9. What is the difference between <code>registers.find(9)</code> and <code>registers[9]</code>?

<details><summary>Answer</summary><code>find</code> returns <code>end()</code> and changes nothing. <code>registers[9]</code> adds an empty entry, so the table claims from then on that register 9 exists.</details>

## Recap

- Join the bytes, shift right by 4, extend the sign from 12 bits, multiply by 0.0625.
- A stand-in made of a `std::map` lets you test the cold without a freezer.
- 0.0625 °C is the step, not the accuracy. Trust changes more than absolute values.

You can now read and decode *this* sensor. The next lesson makes sure that the rest of your program never needs to know which sensor it is.
