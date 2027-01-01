# Several values in one byte: shift, then mask

**Where we are.** With the masks from lesson 2 you can test and change single bits. The porch report's `8d` holds more than yes and no, though: four of its bits together are a number, the count of retries. This lesson gets such a number out of the middle of a byte, and puts one in.

## One drawer, three compartments

A cutlery drawer has compartments, and somebody decided once which one is for the forks. Our status byte is such a drawer:

```text
 bit     7     6   5   4   3     2   1   0
       +-----+---------------+-------------+
       |alarm|    retries    |    lamps    |
       +-----+---------------+-------------+
 8d =    1     0   0   0   1     1   0   1
```

> **Key term — field:** a group of neighbouring bits that make one value.

Nothing in the byte tells you where one field ends and the next begins. The person who designed the format decided that, and has to write it down. Without the drawing, `8d` is 141 and nothing else.

> **Pi 4B limit:** Our lamps field is three bits wide because the breadboard has three LEDs: red is 4, yellow 2, green 1. Eight patterns are all that this board can show, so a fourth bit would have no meaning.

## Slide it down, then cut it off

The lamps are at the bottom of the byte. A mask is enough:

```text
  status       1000 1101     8d
& 0x07         0000 0111     07
  ----------------------
  lamps        0000 0101     5: red and green
```

The retries are in the middle. With a mask alone you would get `0000 1000`, which is 8, but the field contains `0001`. It has to slide down first. That is what the shift operators do:

- `x >> 3` moves every bit three places to the right. The three lowest fall off. If `x` is an `unsigned`, as everywhere in this lesson, zeros come in from the left. (For a negative number it is different. That waits until lesson 5.)
- `x << 3` moves every bit three places to the left. Zeros come in from the right.

```text
  status       1000 1101     8d
  >> 3         0001 0001     11    slide down
& 0x0f         0000 1111     0f    cut off what is above
  ----------------------
  retries      0000 0001     1
```

Look at the middle line. The alarm bit has come down too, and sits right above the field. Without the mask you would read `1 0001`, which is 17 retries. **Remember:** shift down, then mask. The shift gets rid of what is below the field, and the mask of what is above.

You may leave out the mask only if there is nothing above. That is true for the alarm, the topmost field: `status >> 7` is 0 or 1. And only as long as `status` really is a single byte.

The mask for a field of n bits is n ones. `(1u << n) - 1` calculates it: for four bits, `1u << 4` is `1 0000`, and one less is `1111`. We write `1u` and not `1`, so that the mask is an `unsigned`.

```visual
file: slide-then-mask.html
caption: Before you press Step: which bit will stand right above the retries after the shift?
text: The status byte 8d is shown as eight cards under the bit numbers 7 to 0. Each card has a letter for its field: A for the alarm in bit 7, R for the retries in bits 6 to 3, L for the lamps in bits 2 to 0. Below are the places for the mask 0f and for the result. There are three steps, and fields show what you would read at each of them.
  At the start: status is 1 0 0 0 1 1 0 1, hex 8d, the number 141.
  Step 1, status >> 3: all cards move three places to the right. The three L cards fall off, and three zeros come in from the left. Now the row is 0 0 0 1 0 0 0 1. The retries stand in bits 3 to 0, where they should be, but the alarm bit is in bit 4, right above them. Read now, the byte is hex 11, which is 17.
  Step 2: the mask 0 0 0 0 1 1 1 1 is laid under the row. It has holes under the four R cards and cardboard under everything above them. Nothing is calculated yet.
  Step 3, (status >> 3) & 0x0f: the four R cards come through the holes. The alarm bit doesn't, and a 0 takes its place. The result is 0 0 0 0 0 0 0 1: one retry.
  The shift got rid of what was below the field, and the mask of what was above it.
```

**On paper.** Decode `8d` on your sheet: alarm, retries, lamps. First draw a line where one field ends and the next begins: `1 | 0001 | 101`. The fields don't follow the hex digits: the retries take three bits from the first digit and one from the second. Then do the same with the status byte `b2`. The answer is in question 1.

## The way back: cut off, then slide up

To pack a value, do the steps in the opposite order. Mask it, so that it fits its compartment. Shift it up to its place. Then join the fields with `|`.

```text
 alarm   1  ------- << 7 -->  1000 0000
 retries 1  & 0f -- << 3 -->  0000 1000
 lamps   5  & 07 ---------->  0000 0101
                              ---------
 joined with |                1000 1101  = 8d
```

## See it in C++

```cpp
// Three values packed into one status byte, and taken out again.
#include <iomanip>
#include <iostream>
#include <string>

//   bit    7      6 5 4 3     2 1 0
//        alarm    retries     lamps (red = 4, yellow = 2, green = 1)
constexpr unsigned alarm_shift = 7;
constexpr unsigned retries_shift = 3;
constexpr unsigned retries_mask = 0x0F;  // four bits wide, AFTER shifting down
constexpr unsigned lamps_mask = 0x07;    // three bits wide, already at the bottom

void unpack(const std::string& what, unsigned status) {
  std::cout << std::left << std::setw(22) << what << std::hex << std::right << std::setfill('0')
            << std::setw(2) << status << std::dec << std::setfill(' ')
            << "   alarm " << (status >> alarm_shift)
            << ", retries " << ((status >> retries_shift) & retries_mask)
            << ", lamps " << (status & lamps_mask) << "\n";
}

unsigned pack(bool alarm, unsigned retries, unsigned lamps) {
  return (alarm ? 1u : 0u) << alarm_shift | (retries & retries_mask) << retries_shift |
         (lamps & lamps_mask);
}

int main() {
  const unsigned status = 0x8D;
  unpack("the porch report", status);
  std::cout << "retries, mask forgotten: " << (status >> retries_shift) << "\n\n";

  unpack("pack(true, 1, 5)", pack(true, 1, 5));
  unpack("20 retries, no mask", 20u << retries_shift);
  unpack("20 retries, masked", pack(false, 20, 0));
  return 0;
}
```

- The two masks belong to the field **after** the shift. That is why retries has `0x0F` and not `0x78`.
- `unpack` is the first drawing, and `pack` the second one. Read them side by side.
- There are few brackets around the shifts, because C++ does `<<` and `>>` before `&`, `^` and `|`. So `high << 8 | low` means what it looks like. Around `&` next to `|` or a comparison we always put brackets.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m04/fields
the porch report      8d   alarm 1, retries 1, lamps 5
retries, mask forgotten: 17

pack(true, 1, 5)      8d   alarm 1, retries 1, lamps 5
20 retries, no mask   a0   alarm 1, retries 4, lamps 0
20 retries, masked    20   alarm 0, retries 4, lamps 0
```

The first line should match your sheet. The second is the forgotten mask, 17.

The last two lines ask what happens when a value doesn't fit. A field of four bits holds 0 to 15, and somebody passes 20, which is `1 0100`:

- **Without a mask,** the fifth bit slides into the alarm's place. The receiver sees an alarm that nobody raised.
- **With the mask,** it is cut off, and 20 arrives as 4. That is wrong too, but the damage stays in its own field.

Neither is good. A mask protects the neighbours, it doesn't make the value right. Whoever calls `pack` should check the range first, and refuse what doesn't fit.

> **Common mistake:** Counting the shift from the wrong end. The shift is the number of the field's **lowest** bit, not of its highest. Retries are bits 6 to 3, so you shift by 3.

> **Coming from C#:** The same operators, and the same habit of cutting off silently. For a while you may miss `[Flags] enum`. In C++ people use named constants like these.

> **On the bench:** In the tutorial you will send the lamps field to the LEDs with one line per LED. For now, decode the status byte `2e` on paper. (No alarm, 5 retries, lamps 6: red and yellow.) With the board, light its lamps with `gpioset`, and switch them off again.

## Check yourself

1. Decode `8d` and `b2` into alarm, retries and lamps.

<details><summary>Answer</summary><code>8d</code>: alarm 1, retries 1, lamps 5 (red and green). <code>b2</code> is <code>1 0110 010</code>: alarm 1, retries 6, lamps 2 (yellow).</details>

2. Somebody prefers to mask first and shift afterwards. What is the right mask for retries then?

<details><summary>Answer</summary><code>0x78</code>, which is <code>0111 1000</code>: <code>(status &amp; 0x78) &gt;&gt; 3</code>. Both ways are correct. Mixing them is not: <code>(status &amp; 0x0f) &gt;&gt; 3</code> gives 1 for <code>8d</code>, by luck, and is wrong for most other bytes.</details>

3. A field takes bits 5 and 4 of a byte. Write the line that reads it from `x`.

<details><summary>Answer</summary><code>(x &gt;&gt; 4) &amp; 0x03</code>. The lowest bit of the field is number 4, and two bits need the mask <code>0000 0011</code>.</details>

## Recap

- A format decides which bits belong together. The byte itself doesn't say.
- To read a field: shift down, then mask. To write one: mask, then shift up, then join with `|`.
- A mask keeps a value that is too large out of its neighbour's place. It doesn't make it right.

So far, all calculations ran in an `unsigned`. Bytes in C++ are `std::uint8_t`, and with those, something happens behind your back.
