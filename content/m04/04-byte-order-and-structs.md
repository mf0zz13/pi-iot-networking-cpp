# Which byte goes first? Endianness, and why a struct is not a message

**Where we are.** You can decode every byte of the porch report except the pair `01 2c`, the report number. In lesson 3 you read `ff 38` with the first byte as the more significant one, without asking why. This lesson explains that choice, and closes the last gap on your sheet.

## Two ways to write a date

Is 03/04 the third of April or the fourth of March? Both orders are sensible, and people who use only one of them never notice. The trouble starts when a letter crosses a border. Numbers made of several bytes have the same problem, and the border is the network cable.

A 16-bit number has a high byte and a low byte. The number 300 is `0x012c`: high byte `01`, low byte `2c`. Which one goes first?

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

Two details save confusion later. The order of the **bytes** changes; the bits inside each byte stay as they are. And a single byte has no endianness, because there is nothing to swap.

> **Pi 4B limit:** The Pi's processor stores numbers in memory **little-endian** when it runs Linux. So do x86 PCs. The internet's basic protocols send them **big-endian**, which is why big-endian is also called **network byte order**. Every multi-byte number has to be turned round somewhere between the Pi's memory and the cable.

Our own formats in this course are big-endian as well. The bytes then read from left to right like a number on paper, both in this module and in every later protocol.

**On paper.** Decode `01 2c` as a big-endian number: 1 × 256 + 44. Then decode it as if it were little-endian: 44 × 256 + 1. Write the correct one on your sheet. Now all six bytes have a meaning.

## Shifts don't care about memory

You could ask "what is this CPU, and do I need to swap?" Every such question is a chance to get it wrong. There is a better way: **never look at how the number lies in memory.** Work with its value.

`number >> 8` means "the value divided by 256". That is the same on every machine. So:

- **To send big-endian:** first the byte `number >> 8`, then the byte `number`.
- **To receive big-endian:** `first << 8 | second`.

No swap appears anywhere, and no test for the CPU type.

```cpp
// Lesson 4 — how one number lies in memory, and how we put it on the wire.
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
  show("in this CPU's memory:", memory);

  // Shifting asks for "the top 8 bits of the VALUE". Memory order plays no part.
  const std::array<std::uint8_t, 4> wire{
      static_cast<std::uint8_t>(number >> 24), static_cast<std::uint8_t>(number >> 16),
      static_cast<std::uint8_t>(number >> 8), static_cast<std::uint8_t>(number)};
  show("written with shifts:", wire);

  std::cout << "this CPU is " << (std::endian::native == std::endian::little ? "little" : "big")
            << "-endian\n\n";

  // What a receiver gets when it copies wire bytes straight into a number.
  const std::array<std::uint8_t, 2> sequence{0x01, 0x2C};
  std::uint16_t copied = 0;
  std::memcpy(&copied, sequence.data(), sizeof copied);
  std::cout << "01 2c copied:  " << copied << "\n";
  std::cout << "01 2c shifted: " << (sequence[0] << 8 | sequence[1]) << "\n";
}
```

The lines that matter:

- **`std::memcpy(memory.data(), &number, sizeof number)`** copies raw memory. It shows how this CPU keeps the number.
- **The four shifts** put the byte we want in the lowest eight bits, and the cast to `std::uint8_t` cuts off the rest.
- **`std::endian::native`** tells you the CPU's order. It is good for a demo. Code that uses shifts never needs it.

```text
pi@sentinel:~/course/code $ ./build/m04/byte_order
in this CPU's memory:  0d 0c 0b 0a
written with shifts:   0a 0b 0c 0d
this CPU is little-endian

01 2c copied:  11265
01 2c shifted: 300
```

The copy turned report 300 into report 11265. Nothing crashed and nothing warned you. Wrong byte order looks like a plausible number, which makes it hard to notice. A handy check is to print the value in hex: 300 is `0x12c`, 11265 is `0x2c01`. Swapped pairs give it away.

> **Common mistake:** Testing a sender only against your own receiver. If both swap the bytes, both make the same mistake and the test passes. Test against bytes that you worked out by hand. The lab's tests do that.

## See it in C++: why not send the struct?

There is a shortcut that everybody thinks of. The report has four fields, so you make a struct with four fields. A struct is a piece of memory. Send that memory, and at the other end point a `Report*` at the received bytes. No shifting at all!

```cpp
// Lesson 4 — why a struct in memory is not a message.
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <iostream>

struct Report {
  std::uint8_t node;
  std::uint16_t sequence;
  std::uint8_t status;
  std::int16_t temperature;
};

int main() {
  std::cout << "bytes we designed:  6\n";
  std::cout << "sizeof(Report):     " << sizeof(Report) << "\n";
  std::cout << "sequence starts at  " << offsetof(Report, sequence) << "\n";
  std::cout << "temperature at      " << offsetof(Report, temperature) << "\n";

  Report report;
  std::memset(&report, 0xEE, sizeof report);   // pretend this memory held something else before
  report.node = 7;
  report.sequence = 300;
  report.status = 0x8D;
  report.temperature = -200;

  std::array<std::uint8_t, sizeof(Report)> raw{};
  std::memcpy(raw.data(), &report, sizeof report);
  std::cout << "the struct's bytes:";
  for (const std::uint8_t b : raw) {
    std::cout << " " << std::hex << std::setw(2) << std::setfill('0') << int{b};
  }
  std::cout << "\nthe bytes we want:  07 01 2c 8d ff 38\n";
}
```

`offsetof` tells you how many bytes a field is from the start of the struct. Before filling in the fields, the program sets the struct's memory to `ee`, so that you can spot any byte it never writes.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m04/struct_trap
bytes we designed:  6
sizeof(Report):     8
sequence starts at  2
temperature at      6
the struct's bytes: 07 ee 2c 01 8d ee 38 ff
the bytes we want:  07 01 2c 8d ff 38
```

Put the last two lines under each other and count the problems:

1. **The size is wrong.** It is 8, not 6. The compiler wants a 16-bit number to start at an even position, so it leaves a gap after each single byte. Such a rule about allowed positions is called **alignment**. The gaps are called **padding**. Another compiler or CPU may use different ones.
2. **The byte order is wrong.** `2c 01` and `38 ff` lie the way the CPU likes them.
3. **It leaks.** The two `ee` bytes are whatever was in that memory before. In a real program, that could be part of a password, and you would be sending it to strangers.

Going the other way is no better. Pointing a `Report*` at bytes from the network breaks C++'s own rules: those bytes are not a `Report`, and they may start at an address where a `Report` is not allowed to be. There is also nothing to stop you when only three bytes arrived.

| | Copy the struct | Field by field, with shifts |
|---|---|---|
| Size | compiler decides | you decide |
| Byte order | CPU decides | you decide |
| Gaps | contain old memory | none |
| Short message | reads past the end | you can check every step |

You may see code with a "packed" attribute, which removes the padding. It does not fix the byte order or the missing length check, even if both ends were built by the same compiler.

You may also meet functions called `htons` and `ntohs`, "host to network" and back. They swap a number if the CPU needs it. Module 07 uses them where the operating system asks for them. For our own messages, shifts are enough.

> **Key term — serialising:** turning values into an agreed sequence of bytes. **Parsing** or **decoding** is the way back.

> **Coming from C#:** `BinaryWriter` and `BinaryReader` do this job in .NET, and they write little-endian. In the lab you build the same pair for C++, in big-endian, with your own bounds check.

> **On the bench:** Run `byte_order` on the Pi and look for "little-endian". Then change `sequence` in the demo to `{0x2C, 0x01}`, rebuild with `cmake --build build/m04 -j2`, and predict both numbers before you run it. (The labels are fixed text and will still say `01 2c`.)

## Check yourself

1. Write the number 1000 as two bytes, big-endian and little-endian.

<details><summary>Answer</summary>1000 = 3 × 256 + 232, which is <code>0x03e8</code>. Big-endian: <code>03 e8</code>. Little-endian: <code>e8 03</code>.</details>

2. Would `number >> 8` need to change on a big-endian CPU?

<details><summary>Answer</summary>No. It works on the value, not on memory. That is why the course uses shifts.</details>

3. Your struct has two `std::uint8_t` fields and nothing else, so it has no padding and no byte order. Is it safe to point it at received data now?

<details><summary>Answer</summary>Two of the problems are gone, but one byte may have arrived instead of two, and nothing checks that. The next person who adds a 16-bit field also brings the other problems back.</details>

## Recap

- Big-endian sends the most significant byte first. It is the network's order and ours.
- The Pi's memory is little-endian. Shifts work on values, so they give the same bytes everywhere.
- Never send a struct's memory. It has gaps, the CPU's byte order and no length check.

Your sheet is complete: node 7, report 300, alarm, 1 retry, lamps 5, −2.00 °C. But you had all six bytes in front of you. Lesson 5 is about the day when the message is shorter than it claims to be.
