# Eight switches: masks

**Where we are.** In lesson 1 you wrote `8d` as `1000 1101`. You can see its eight switches, but C++ always hands you the whole byte. In module 03 you already used a way in: `values.bits & 1` looked at the first line only, and `|` joined the flags of a request. Now these tools get their names and their rules.

## A stencil over the byte

Think of a sheet of cardboard with holes in it, laid over the byte. You see only the bits under the holes. In C++ the sheet is a number as well: a 1 is a hole, and a 0 is cardboard.

> **Key term — mask:** a number whose 1 bits mark the places you care about. `0x80` is `1000 0000`: it marks bit 7. `0x05` is `0000 0101`: it marks bits 0 and 2.

Four **bitwise operators** work on each place separately, without looking at its neighbours:

| Operator | Name | The result bit is 1 when | You use it to |
|---|---|---|---|
| `a & b` | AND | both are 1 | look through the holes |
| `a \| b` | OR | at least one is 1 | switch bits on |
| `a ^ b` | XOR | the two are different | switch bits over |
| `~a` | NOT | the bit was 0 | turn a stencil inside out |

Here is the question "is the alarm bit on?":

```text
  status       1000 1101     8d
& alarm        1000 0000     80
  ----------------------
               1000 0000     not 0, so: yes
```

And "is yellow, bit 1, on?":

```text
  status       1000 1101     8d
& yellow       0000 0010     02
  ----------------------
               0000 0000     0, so: no
```

The result of `&` is 0 or not 0. It isn't always 1: for the alarm it is 128. So compare with 0.

## Four sentences to remember

| You want to | Write | What happens to the other seven bits |
|---|---|---|
| test a bit | `(x & mask) != 0` | they are left out |
| switch it on | `x \|= mask` | nothing |
| switch it off | `x &= ~mask` | nothing |
| switch it over | `x ^= mask` | nothing |

The third one deserves a second look. To switch the alarm off, you want to *keep* everything else. So you need a stencil with a hole everywhere except at bit 7. That is `~alarm`, the mask turned inside out:

```text
  status       1000 1111     8f
& ~alarm       0111 1111     7f
  ----------------------
               0000 1111     0f     alarm off, the rest kept
```

The drawing shows only the lowest eight bits. `alarm` is an `unsigned` with 32 bits, and `~` turns all of them: `~alarm` is really `ffffff7f`. Here that does no harm, because the upper bits of `status` are 0, and `&` keeps them 0.

You will meet these four sentences wherever hardware or a network protocol is involved. The kernel's `config.flags` in module 03 was one of them: `flags |= ACTIVE_LOW` switched one more bit on.

## See it in C++

`demos/switches.cpp` does all four with the status byte of the porch report:

```cpp
// Eight switches in one byte: look at one, switch it on, off or over, and leave the others alone.
#include <iomanip>
#include <iostream>
#include <string>

constexpr unsigned alarm = 0x80;   // 1000 0000
constexpr unsigned red = 0x04;     // 0000 0100
constexpr unsigned yellow = 0x02;  // 0000 0010
constexpr unsigned green = 0x01;   // 0000 0001

std::string to_binary(unsigned value) {
  std::string text;
  for (unsigned place = 0x80; place > 0; place = place / 2) {
    text += (value & place) != 0 ? '1' : '0';
    if (place == 0x10) text += ' ';
  }
  return text;
}

void show(const std::string& what, unsigned status) {
  std::cout << std::left << std::setw(22) << what << to_binary(status) << "\n";
}

int main() {
  unsigned status = 0x8D;
  show("at the start", status);
  std::cout << "  alarm:  " << ((status & alarm) != 0 ? "on" : "off") << "\n";
  std::cout << "  yellow: " << ((status & yellow) != 0 ? "on" : "off") << "\n";

  status |= yellow;
  show("yellow on", status);
  status |= yellow;
  show("yellow on, again", status);
  status &= ~alarm;
  show("alarm off", status);
  status ^= red;
  show("red over", status);
  status ^= red;
  show("red over, again", status);

  std::cout << "\n";
  show("red | green", red | green);
  show("with + instead of |", status + yellow);  // yellow is on already: watch what this does
  return 0;
}
```

- The masks have names. `status & alarm` explains itself, and `status & 0x80` sends the reader to the documentation.
- `to_binary` asks each place "is this bit on?". Compare it with lesson 1, where it had to subtract.
- `status` is an `unsigned`, with plenty of room, although we use eight bits only. Lesson 4 shows why that saves trouble.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m04/switches
at the start          1000 1101
  alarm:  on
  yellow: off
yellow on             1000 1111
yellow on, again      1000 1111
alarm off             0000 1111
red over              0000 1011
red over, again       0000 1111

red | green           0000 0101
with + instead of |   0001 0001
```

Follow the output with your finger on the binary digits. Three things to see:

1. **Each of the first steps changes one digit at most.** Switching on what is on already changes nothing.
2. **XOR twice brings you back.** `red over` and `red over, again` end where they began.
3. **The last line is a bug.** `status + yellow` looks like "add the yellow bit". But yellow was on already, so 2 + 2 made 4, and that carried on into the next places: `0000 1111` became `0001 0001`. Red, yellow and a neighbour have changed. `+` works on numbers and carries. `|` works on switches and doesn't.

> **Common mistake:** `if (status & yellow == 0)`. C++ does the comparison first, so this means `status & (yellow == 0)`, which is `status & 0`, and is never true. Put brackets around the `&`: `(status & yellow) == 0`. With `-Wall`, GCC warns: `suggest parentheses around comparison in operand of ‘&’`. It is right.

> **Coming from C#:** The operators are the same, and so is the order: C# compares first as well. But there `status & (yellow == 0)` doesn't compile, because one side is a number and the other a `bool`. C++ turns the `bool` into 0 or 1 and goes on.

> **Pi 4B limit:** Why do people care about single bits, with gigabytes of memory? Because your Pi talks to things that are much smaller. A sensor chip has a handful of bytes for all its settings, and a slow radio link charges for each one. You didn't choose their format, and you have to read it.

> **On the bench:** Look at the end of the output line `red over`: `1011`. The last three digits are the lamps: 0 for red, 1 for yellow, 1 for green. With the board, light that pattern with `gpioset`, as in lesson 1, and switch it off again afterwards.

## Check yourself

1. What do `x &= ~0x40` and `x &= 0x40` do?

<details><summary>Answer</summary>The first switches bit 6 off and keeps the other seven. The second keeps bit 6 and switches the other seven <em>off</em>. Take <code>4a</code>, which is <code>0100 1010</code>. The first gives <code>0a</code>, as you want. Without the <code>~</code> you get <code>40</code>: the only bit that is still on is the one you wanted off. If bit 6 was off already, you get <code>00</code>. Then bit 6 looks right, and the damage is in the other seven. That is how a forgotten <code>~</code> survives a test.</details>

2. A colleague tests the alarm with `if ((status & 0x80) == 1)`. Why is it never true?

<details><summary>Answer</summary>The result is 0 or 0x80, which is 128. It is never 1. Compare with 0: <code>(status &amp; 0x80) != 0</code>.</details>

3. Red and green shall be on and yellow off. The alarm bit and all others must stay as they are. Which two steps do it?

<details><summary>Answer</summary><code>status |= red | green;</code> and <code>status &amp;= ~yellow;</code>. The order doesn't matter. <code>status = red | green;</code> would also clear the alarm.</details>

## Recap

- A mask marks places. `&` looks, `|` switches on, `& ~` switches off, `^` switches over.
- The result of `&` is 0 or not 0. Compare it with 0, and put brackets around it.
- `|` is not `+`: adding a bit that is on already changes its neighbours.

One question to one bit is easy now. But bits 3 to 6 of `8d` belong together, and make one number. How do you get that out?
