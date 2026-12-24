# Masks and shifts: many values in one byte

**Where we are.** In lesson 1 you wrote `8d` as `1000 1101`. In the porch report, that byte carries three separate facts. You can see the bits, but C++ can only read or write a whole byte at a time, so you need a way to reach the bits inside it.

## Why anybody packs bits

An alarm is on or off. That is one bit. Spending a whole byte on it wastes seven. One wasted byte does not matter to a Pi, but it matters to a small sensor chip or a slow radio link. So hardware and network protocols pack small values side by side in one byte. You did not choose their format, and you still have to read it.

Here is the status byte of the porch report:

```text
 bit     7     6   5   4   3     2   1   0
       +-----+---------------+-------------+
       |alarm|    retries    |    lamps    |
       +-----+---------------+-------------+
 8d =    1     0   0   0   1     1   0   1
```

> **Pi 4B limit:** The lamps field is three bits wide because our breadboard has three LEDs: red = 4, yellow = 2, green = 1. Eight combinations are all that this board can show, so a fourth bit would have no meaning here.

The person who writes the format decides which bits belong together. Nothing in the byte says so. That is why every binary format needs a written description.

## Four tools

The **bitwise operators** work on each bit position separately. Picture a stencil: a sheet with holes, laid over the byte.

| Operator | Name | Result bit is 1 when | Used to |
|---|---|---|---|
| `a & b` | AND | both are 1 | keep some bits, clear the rest |
| `a \| b` | OR | at least one is 1 | switch bits on |
| `a ^ b` | XOR | the two differ | flip bits |
| `~a` | NOT | the bit was 0 | turn a stencil inside out |

> **Key term — mask:** a value whose 1 bits mark the positions you care about. `0x07` is `0000 0111`: it marks the lowest three.

With a mask, `&` works like the stencil:

```text
  status       1000 1101     8d
& mask         0000 0111     07
  ----------------------
  lamps        0000 0101     05  → red and green
```

The other two tools move bits. `x >> 3` moves every bit three places to the right, and the three lowest fall off. `x << 3` moves them to the left and fills up with zeros. One place left doubles the number, so `1 << 3` is 8.

A field in the middle of a byte needs both: **shift it down, then mask it.**

```text
  status       1000 1101     8d
  >> 3         0001 0001     11
& mask         0000 1111     0f
  ----------------------
  retries      0000 0001     01
```

To see that the mask is needed, look at the middle line. The alarm bit came down as well, and without the mask you would read 17 retries. The result is right without a mask only when every bit above the field is 0, and you can't count on that.

**On paper.** On your sheet, decode byte 3, `8d`: alarm, retries, lamps. Then decode the status byte `b2` the same way. The answers are in question 1 below.

### Four sentences to remember

| You want to | Write |
|---|---|
| test a bit | `(x & mask) != 0` |
| set a bit | `x \|= mask` |
| clear a bit | `x &= ~mask` |
| flip a bit | `x ^= mask` |

Two ways to build a mask are worth knowing. `1u << n` has a single 1, at bit n. And `(1u << n) - 1` has the lowest n bits set: `1u << 4` is `1 0000`, and one less is `1111`.

In C++ you can also write a number in binary, with the prefix `0b`. `0b101`, `0x5` and `5` are the same number.

## See it in C++

```cpp
// Lesson 2 — several small values packed into one status byte.
#include <cstdint>
#include <iomanip>
#include <iostream>

//   bit    7      6 5 4 3     2 1 0
//        alarm    retries     lamps (red = 4, yellow = 2, green = 1)
constexpr std::uint8_t alarm_bit = 0x80;
constexpr unsigned retries_shift = 3;
constexpr std::uint8_t retries_mask = 0x0F;   // four bits wide, AFTER shifting down
constexpr std::uint8_t lamps_mask = 0x07;     // three bits wide

std::uint8_t pack(bool alarm, unsigned retries, unsigned lamps) {
  unsigned status = 0;
  if (alarm) status |= alarm_bit;
  status |= (retries & retries_mask) << retries_shift;
  status |= lamps & lamps_mask;
  return static_cast<std::uint8_t>(status);
}

void show(const char* label, unsigned value) {
  std::cout << std::left << std::setw(26) << label << std::right << "0x" << std::hex
            << std::setw(2) << std::setfill('0') << value << std::setfill(' ') << std::dec << "\n";
}

int main() {
  std::uint8_t status = 0x8D;
  show("status", status);

  std::cout << "alarm    " << ((status & alarm_bit) != 0) << "\n";
  std::cout << "retries  " << ((status >> retries_shift) & retries_mask) << "\n";
  std::cout << "lamps    " << (status & lamps_mask) << "\n\n";

  status |= 0x02;                                    // yellow on
  show("after setting bit 1", status);
  status &= static_cast<std::uint8_t>(~alarm_bit);   // alarm off, everything else kept
  show("after clearing the alarm", status);
  status ^= 0x04;                                    // red changes over
  show("after flipping bit 2", status);

  std::cout << "\n";
  show("packed from 1, 1, 5", pack(true, 1, 5));
  show("retries = 20 is cut off", pack(false, 20, 0));

  std::cout << "\nThe type of ~status is int, not a byte:\n";
  std::cout << "~status                   0x" << std::hex << ~status << "\n";
  show("cast back to one byte", static_cast<std::uint8_t>(~status));
}
```

The lines that matter:

- **Named constants.** `status & alarm_bit` explains itself. `status & 0x80` sends the reader back to the documentation.
- **`(status >> retries_shift) & retries_mask`** is "shift down, then mask", exactly as on paper.
- **`pack` masks before it shifts up.** Without the mask, 20 retries (`1 0100`) would spill into the alarm bit and raise a false alarm. With the mask, only the low four bits survive and 20 is stored as 4. That is wrong too, but it damages only its own field. A careful caller checks the range first.
- **`static_cast<std::uint8_t>`** appears wherever a result goes back into a byte. The next section explains why.

## The compiler works in int

C++ does not calculate with bytes. Before an operator like `~`, `<<` or `|` sees a `std::uint8_t`, the value is turned into an `int`, which is 32 bits wide on the Pi. This is called **integer promotion**. Usually it helps you: `byte << 8` does not lose its bits, because there is room above.

In three places it surprises people:

1. **`~x` has 32 bits.** For a status of `0x0b` you get `0xfffffff4`, not `0xf4`. Cast back to a byte before you store or compare it.
2. **`byte << 24` can turn negative.** `int` uses its top bit for the sign, which is the subject of lesson 3. If the byte is `0x80` or more and you put the result into a 64-bit variable, the upper half fills with ones. Turn the byte into the wide type **first**, then shift.
3. **Shifting a 32-bit value by 32 or more is undefined behaviour.** You may get 0, the old value, or anything else. The compiler promises nothing.

> **Common mistake:** Writing `status & lamps_mask == 5`. In C++, `==` is applied before `&`, so this means `status & (lamps_mask == 5)`. Put brackets around every `&`, `|` and `^` that stands next to a comparison. `-Wall` warns about this one. Read the warning.

> **Coming from C#:** The operators look the same, and C# also promotes bytes to `int`. But C# refuses `byte b = x | y;` without a cast. C++ accepts it and cuts off the upper bits without a word, unless you ask for extra warnings. The explicit cast tells the reader that the cut is intended.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m04/masks
status                    0x8d
alarm    1
retries  1
lamps    5

after setting bit 1       0x8f
after clearing the alarm  0x0f
after flipping bit 2      0x0b

packed from 1, 1, 5       0x8d
retries = 20 is cut off   0x20

The type of ~status is int, not a byte:
~status                   0xfffffff4
cast back to one byte     0xf4
```

Follow the middle block on paper: `8d`, then bit 1 on, then bit 7 off, then bit 2 flipped. After each step only one binary digit should differ.

> **On the bench:** `status & 0x07` is a number from 0 to 7, and so is your row of LEDs. In the tutorial you send one to the other. For now, find the pattern for the last status byte, `0b`, and light it with `gpioset` as in lesson 1.

## Check yourself

1. Decode the status bytes `8d` and `b2` into alarm, retries and lamps.

<details><summary>Answer</summary><code>8d</code>: alarm 1, retries 1, lamps 5 (red and green). <code>b2</code> is <code>1 0110 010</code>: alarm 1, retries 6, lamps 2 (yellow).</details>

2. What does `x &= ~0x40` do, and what does `x |= 0x40` do?

<details><summary>Answer</summary>The first clears bit 6 and keeps the other seven. The second sets bit 6 and keeps the other seven. Neither cares what bit 6 was before.</details>

3. Why is the mask for retries `0x0F` and not `0x78`?

<details><summary>Answer</summary>We shift first, so the field is already at the bottom when the mask is applied. If you mask first, you need <code>0x78</code>: <code>(status &amp; 0x78) &gt;&gt; 3</code>. Both are correct. Pick one order and keep to it.</details>

## Recap

- `&` keeps, `|` sets, `^` flips, `~` inverts. A mask says where.
- To read a field, shift down and mask. To write one, mask and shift up.
- C++ calculates in `int`. Cast back to `std::uint8_t` when the result is a byte again.

Byte 3 is solved. Bytes 4 and 5, `ff 38`, are supposed to be a temperature below zero, and nothing you know so far can produce a minus sign.
