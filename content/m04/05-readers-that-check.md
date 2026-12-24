# Readers and writers: messages you can build, dump and distrust

**Where we are.** You decoded the whole porch report by hand, and lesson 4 showed that field by field, with shifts, is the right way to do it in C++. So far the message was complete and honest. This lesson adds text of any length, looks at bytes the way professionals do, and prepares you for messages that lie. After that you have everything you need for the lab.

## A message with a name in it

The node on the porch wants to send its name too. A number has a fixed size, but a name can be long or short. How does the reader know where it stops?

A common answer is to send the length first, then the characters:

```text
  05   70  6f  72  63  68
  |    '-------------------  p o r c h
  '--- 5 characters follow
```

Text is bytes as well. Each letter has an agreed number: `A` is `0x41`, `a` is `0x61`, the digit `0` is `0x30`, a space is `0x20`. This table is called **ASCII**. Its printable characters run from `0x20` (space) to `0x7e` (`~`). Below and above that range are bytes that don't show anything useful on a terminal, and some even confuse it.

**On paper.** Encode the name `hi` with a length in front. `h` is the letter number 8 of the alphabet and `a` is `0x61`, so `h` is `0x68`. You should get three bytes.

## Looking at bytes: the hexdump

A **hexdump** shows the same bytes twice: as hex on the left, and as text on the right, with a dot for everything that is not printable. The Pi has a tool for this, `od`:

```text
pi@sentinel:~/course/code $ printf '\x07\x01\x2c\x8d\xff\x38hi' | od -A x -t x1z
000000 07 01 2c 8d ff 38 68 69                          >..,..8hi<
000008
```

The first column is the **offset**, the position of the line's first byte. It is in hex too, and each line holds 16 bytes, so the offsets go 0, 10, 20. That makes counting easy: the third byte in line `0010` is byte `0x12`.

Look at the right-hand side. `2c` shows up as a comma and `38` as the digit 8. They are not text; the dump can't know that. `hi` really is. You decide what the bytes mean.

You will write your own hexdump in the lab. When a protocol misbehaves in a later module, dumping the bytes is the first thing to do.

## A reader is a position

When you decoded on paper, your finger moved along the bytes: one for the node, two for the number, and so on. In code the finger is a variable called `position`. Every read does three things, **in this order**:

1. Are there enough bytes left? If not, refuse.
2. Take the bytes.
3. Move the position.

```text
 bytes      05 | 70 6f 72 63 68
                 ^
 position = 1    |---- remaining = 5 ----|
```

> **Key term — bounds check:** testing that a position lies inside the data *before* using it. In C++ nobody does this for you. `span[i]` past the end reads whatever memory comes next.

> **Coming from C#:** An array index that is too large throws an exception in C#. In C++ it is undefined behaviour: maybe a crash, maybe a silent leak of other data. A famous class of security holes comes from exactly this: the message says "give me back 60000 bytes", and the program believes it.

## The check that overflows

Step 1 looks harmless, but one natural way to write it is wrong:

```text
 if (position + length > size)  refuse      wrong
 if (length > size - position)  refuse      right
```

In mathematics these are the same. In C++, `std::size_t` has a largest value, and one step past it is 0 again, like the counter wheels in lesson 3. If a sender can choose a gigantic `length`, the sum wraps round to a small number and the check says "fine". The subtraction is safe because `position` is never larger than `size`: your own code moves it, never the sender.

Two near misses are worth knowing:

- `size - length < position` looks like the safe form, but here the subtraction itself goes below zero and wraps when `length` is too large.
- `length >= size - position` never reads too far, but it refuses a field that ends exactly at the end of the message. That field fits.

## See it in C++

```cpp
// Lesson 5 — a message that says how long its text is, and a message that lies about it.
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

// Layout: 1 byte length, then that many characters.
std::string read_name(std::span<const std::uint8_t> message) {
  std::size_t position = 0;

  if (message.size() - position < 1) throw std::runtime_error("no length byte");
  const std::size_t length = message[position];
  position += 1;

  const std::size_t remaining = message.size() - position;
  if (length > remaining) {
    throw std::runtime_error("says " + std::to_string(length) + " bytes, but only " +
                             std::to_string(remaining) + " are left");
  }
  const std::span<const std::uint8_t> text = message.subspan(position, length);
  return std::string(text.begin(), text.end());
}

void attempt(const char* label, const std::vector<std::uint8_t>& message) {
  try {
    const std::string name = read_name(message);
    std::cout << label << "name = \"" << name << "\"\n";
  } catch (const std::runtime_error& problem) {
    std::cout << label << "rejected: " << problem.what() << "\n";
  }
}

int main() {
  attempt("honest   ", {0x05, 'p', 'o', 'r', 'c', 'h'});
  attempt("cut off  ", {0x05, 'p', 'o'});
  attempt("lying    ", {0xFF, 'p', 'o', 'r', 'c', 'h'});
  attempt("empty    ", {});

  // Two ways to write the check, with a length so large that the sum wraps round.
  const std::size_t size = 6;
  const std::size_t position = 1;
  const std::size_t length = static_cast<std::size_t>(-1);   // the largest size_t there is
  std::cout << std::boolalpha;
  std::cout << "\nposition + length:              " << position + length << "\n";
  std::cout << "position + length > size:       " << (position + length > size) << "\n";
  std::cout << "length > size - position:       " << (length > size - position) << "\n";
}
```

The lines that matter:

- **`message.subspan(position, length)`** gives a view of a part of the span: start at `position`, take `length` elements. It is like `span.first(n)` from module 02, but it can start anywhere. It copies nothing and **checks nothing**. The `if` above it is the only protection.
- **`const std::size_t length = message[position];`** comes after the first check. Even the length byte itself might be missing.
- **`std::string(text.begin(), text.end())`** copies the bytes into text, so the result stays valid when the message is gone.
- **The error is an exception.** A damaged message is not the reader's fault, and there is no sensible value to return. The caller decides whether to log it, ignore it or stop talking to that sender.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m04/length_lies
honest   name = "porch"
cut off  rejected: says 5 bytes, but only 2 are left
lying    rejected: says 255 bytes, but only 5 are left
empty    rejected: no length byte

position + length:              0
position + length > size:       false
length > size - position:       true
```

The last three lines show the trap. The sum came out as 0, so the first form of the check says that the message is *not* too short. The second form catches it.

## One check, not twenty

`read_name` needs two checks for two fields. A real message has twenty fields, and someone will forget one. So the lab puts the check in **one place**: a class called `ByteReader`, which owns the position. Every read goes through a single function, `bytes(n)`. Get that one right, and every message format in this course is safe from short messages.

| `ByteWriter` | `ByteReader` |
|---|---|
| owns a growing vector | looks at bytes that others own |
| `u8` `u16` `u32` `u64` append a number | the same names read one back |
| `bytes` and `text` append raw data | `bytes(n)` returns a view of n bytes |
| cannot fail in normal use | throws `ParseError` past the end |

Two ideas help you with them.

**Reading a number of any size.** How do you read the decimal number 472 one digit at a time, without knowing how many digits will come? Start at 0. For each digit, multiply what you have by 10 and add the digit: 4, then 47, then 472. A big-endian number is the same, with bytes as digits and 256 in place of 10. And multiplying by 256 is a shift by 8.

**Chaining.** A writer function can end with `return *this;`, which gives back the writer itself. Then calls line up like the format description:

```text
w.u8(7).u16(300).u8(0x8d).u16(0xff38);
```

> **Common mistake:** Keeping a view longer than its data. A `ByteReader` and the views it returns only *look* at bytes. If the vector is destroyed or grows, they point at memory that is no longer yours. Copy what you want to keep, as `read_name` does.

> **On the bench:** Dump something that your own Pi wrote: `od -A x -t x1z /sys/class/thermal/thermal_zone0/temp`. The temperature is sent as text, one byte per digit, and the `0a` at the end is the newline. In the tutorial you do it the compact way, as two bytes, and the LEDs join in.

## Check yourself

1. A message is `03 6f 6b`. The first byte is a length. What should the reader do?

<details><summary>Answer</summary>Refuse it. Three bytes are promised, but only two are left. Returning "ok" would hide the damage, and reading a third byte would leave the message.</details>

2. In a hexdump with 16 bytes per line, which byte is the first one in the line that starts with `0030`?

<details><summary>Answer</summary>The offset is hex: <code>0x30</code> = 48. It is byte number 48, counting from 0.</details>

3. Read the bytes `01 02 03` as one big-endian number with the "multiply and add" method.

<details><summary>Answer</summary>1, then 1 × 256 + 2 = 258, then 258 × 256 + 3 = 66051, which is <code>0x010203</code>.</details>

## Recap

- Text of variable length needs its length in front, and a reader that does not believe it.
- Check first, then take, then move. Compare the length with what remains, never with a sum.
- Put the check into one function and send every read through it.

In the tutorial you build a program that does by code what your sheet did by pencil, and shows the lamp bits on the breadboard.
