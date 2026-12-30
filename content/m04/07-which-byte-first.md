# Which byte goes first?

**Where we are.** One gap is left on your sheet: `01 2c`, the report number. You have read `ff 38` with the first byte as the more significant one, because lesson 5 told you to. This lesson explains that choice, shows that your Pi makes the opposite one in its own memory, and gives you a way to write numbers that never has to care.

## Two ways to write a date

Is 03/04 the third of April or the fourth of March? Both orders make sense, and people who only know one of them never notice. The trouble begins when a letter crosses a border.

Numbers made of several bytes have the same problem. The number 300 is `0x012c`: the high byte is `01`, the low byte `2c`. Which one goes first?

> **Key term — endianness:** the order in which the bytes of one number are stored or sent. **Big-endian** puts the most significant byte first, the way we write numbers. **Little-endian** puts the least significant byte first.

```text
 the number 0x0a0b0c0d in four bytes

 position         0    1    2    3
                +----+----+----+----+
 big-endian     | 0a | 0b | 0c | 0d |
                +----+----+----+----+
 little-endian  | 0d | 0c | 0b | 0a |
                +----+----+----+----+
```

Two details prevent confusion later. Only the order of the **bytes** changes; the bits inside each byte stay as they are. And a single byte has no endianness, because there is nothing to swap.

> **Pi 4B limit:** Under Raspberry Pi OS the processor keeps its numbers in memory **little-endian**. So does an ordinary PC. The internet's basic protocols send them **big-endian**, which is why that order is also called **network byte order**. Every number of more than one byte has to be turned round somewhere between the Pi's memory and the cable.

Our own messages in this course are big-endian too. The bytes then read from left to right, like a number on paper.

**On paper.** Decode `01 2c` as big-endian: 1 × 256 + 44. Then as if it were little-endian: 44 × 256 + 1. Write the right one on your sheet. Now all six bytes have a meaning.

## Shifts don't look at memory

You could ask "which processor is this, and do I have to swap?" Every such question is a chance to get it wrong. There is a better way: don't look at how the number lies in memory. Work with its **value**.

For an unsigned number, `number >> 8` means "divided by 256", on every machine. So:

- **To send 16 bits big-endian:** first the byte `number >> 8`, then the byte `number`.
- **To receive them:** `first << 8 | second`.

A signed number, like the temperature, is turned into its unsigned pattern first: `static_cast<std::uint16_t>(temperature)`, as in lesson 5.

There is no swap and no question about the processor. With four bytes it works the same way: `number >> 24`, `number >> 16`, `number >> 8`, and `number` itself. If you copied the memory instead, the message would start with the *least* significant byte, and whoever reads it big-endian would get another number.

```visual
file: value-not-memory.html
caption: Where do the bytes of the message come from? Compare the two ways.
text: The number 0x0a0b0c0d is shown twice: as it lies in the Pi's memory at the positions 0 to 3, which is 0d 0c 0b 0a, and as a value, 0a 0b 0c 0d. Below are the four empty places of the message. You choose how it is written.
  With shifts there are four steps. number >> 24 puts 0a in place 0, number >> 16 puts 0b in place 1, number >> 8 puts 0c in place 2, and number without a shift puts 0d in place 3. Each byte comes from the row with the value. The message is 0a 0b 0c 0d, and whoever reads it big-endian gets 0x0a0b0c0d.
  With memcpy there is one step. All four bytes come from the row with the memory, in the order in which they lie there. The message is 0d 0c 0b 0a, and whoever reads it big-endian gets 0x0d0c0b0a, another number.
  The shifts never look at the memory. So nobody has to swap anything, and nobody has to know how the processor stores its numbers.
```

And with more than two bytes? Think of somebody dictating a decimal number to you, digit by digit, without saying how long it is: "4, 7, 2". You start with 0. For each new digit, you multiply what you have by 10 and add the digit: 4, then 47, then 472. Big-endian bytes work the same way, with 256 in place of 10:

| Next byte | What you have | Value |
|---|---|---|
| (start) | | 0 |
| `01` | 0 × 256 + 1 | 1 |
| `02` | 1 × 256 + 2 | 258 |
| `03` | 258 × 256 + 3 | 66,051, which is `0x010203` |

Multiplying by 256 is a shift by 8. One small loop reads a number of 1, 2, 4 or 8 bytes. You write it in the lab.

## See it in C++

```cpp
// How one number lies in this computer's memory, and how we put it on the wire.
#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <span>

void show(const char* label, std::span<const std::uint8_t> bytes) {
  std::cout << std::left << std::setw(22) << label << std::right << std::hex << std::setfill('0');
  for (const std::uint8_t b : bytes) std::cout << " " << std::setw(2) << int{b};
  std::cout << std::dec << std::setfill(' ') << "\n";
}

int main() {
  const std::uint32_t number = 0x0A0B0C0D;

  // memcpy copies the bytes exactly as they lie in memory.
  std::array<std::uint8_t, 4> memory{};
  std::memcpy(memory.data(), &number, sizeof number);
  show("in this Pi's memory:", memory);

  // A shift works on the VALUE. How the number lies in memory plays no part.
  const std::array<std::uint8_t, 4> wire{
      static_cast<std::uint8_t>(number >> 24), static_cast<std::uint8_t>(number >> 16),
      static_cast<std::uint8_t>(number >> 8), static_cast<std::uint8_t>(number)};
  show("written with shifts:", wire);

  const bool little = std::endian::native == std::endian::little;
  const bool big = std::endian::native == std::endian::big;
  std::cout << "this processor is " << (little ? "little-endian" : big ? "big-endian" : "neither") << "\n\n";

  // What a receiver gets when it copies the bytes of a message straight into a number.
  const std::array<std::uint8_t, 2> received{0x01, 0x2C};
  std::uint16_t copied = 0;
  std::memcpy(&copied, received.data(), sizeof copied);
  std::cout << "01 2c, copied:   " << copied << "\n";
  std::cout << "01 2c, shifted:  " << (received[0] << 8 | received[1]) << "\n";
  return 0;
}
```

- `std::memcpy(to, from, count)` from `<cstring>` copies `count` bytes from one address to another, as they lie there. Here it shows us the number the way the processor keeps it.
- The four shifts move the byte we want into the lowest eight bits. The cast to `std::uint8_t` cuts off the rest.
- `std::endian::native` is a constant from `<bit>`, new in C++20. It tells you about the processor that the program is compiled for. On every machine of this course it equals `std::endian::little`. The other name is `std::endian::big`. The standard allows processors with a mixed order too, and there `native` equals neither. So the demo asks for both. It is good for a demo and for curious people. Code that shifts never needs it.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m04/byte_order
in this Pi's memory:   0d 0c 0b 0a
written with shifts:   0a 0b 0c 0d
this processor is little-endian

01 2c, copied:   11265
01 2c, shifted:  300
```

The copy has turned report 300 into report 11265. Nothing crashed, and nothing warned you. A wrong byte order gives a number that looks quite normal, and that makes it hard to notice. Print a suspicious number in hex: 300 is `0x12c`, and 11265 is `0x2c01`. Swapped pairs give it away.

> **Common mistake:** Testing your writer only with your own reader. If both have the order wrong, the two mistakes cancel out, and the test passes. It fails on the day when somebody else's program sends the first message. Test against bytes that you worked out by hand. The lab's tests do that.

> **Coming from C#:** `BinaryWriter` and `BinaryReader` in .NET write little-endian, always. If a C# program is on the other end, agree on the order first. .NET has `BinaryPrimitives.WriteUInt16BigEndian` for our kind.

You will also meet functions named `htons` and `ntohs`, "host to network short" and back. They swap the bytes if the processor needs it. Module 07 uses them where the operating system demands it. For our own messages, shifts are enough.

> **On the bench:** Copy the demo to `~/bench`, change `received` to `{0x2C, 0x01}`, compile it with `g++ -std=c++20 ~/bench/byte_order.cpp -o ~/bench/byte_order`, and predict both numbers before you run it. (The labels are fixed text and still say `01 2c`.)

## Check yourself

1. Write the number 1000 as two bytes, big-endian and little-endian.

<details><summary>Answer</summary>1000 = 3 × 256 + 232, which is <code>0x03e8</code>. Big-endian: <code>03 e8</code>. Little-endian: <code>e8 03</code>.</details>

2. Would `number >> 8` have to change on a big-endian processor?

<details><summary>Answer</summary>No. It works on the value and not on memory. That is why the course uses shifts.</details>

3. A sensor reports 5 °C, and your program shows 1280. What do you suspect?

<details><summary>Answer</summary>Swapped bytes. 5 is <code>00 05</code>, and 1280 is <code>0x0500</code>. A factor of 256 between the right number and the wrong one is typical for small values.</details>

## Recap

- Big-endian sends the most significant byte first. It is the network's order, and ours.
- The Pi's memory is little-endian. `memcpy` shows that, and shifts don't care.
- To read a number of any size: start at 0, and for each byte shift by 8 and add.

Your sheet is complete: node 7, report 300, alarm, 1 retry, lamps 5, −2.00 °C. That was a lot of work for six bytes. Couldn't you make a struct with these fields and send its memory? Many people try.
