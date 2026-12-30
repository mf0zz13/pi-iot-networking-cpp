# Bytes as text: reading a hexdump

**Where we are.** You can read any row of bytes as numbers, if you have the format. But when something goes wrong, you first want to *see* what has arrived: all of it, before anybody interprets it. This lesson shows how text looks as bytes, and how professionals look at bytes they don't trust.

## An agreed list of characters

Somebody numbered the letters. That is all there is to it. The list is called **ASCII**, and nearly every computer has used it for decades:

| Characters | Hex | Worth knowing |
|---|---|---|
| space | `20` | the first one that is printable |
| `0` to `9` | `30` to `39` | the low nibble is the digit |
| `A` to `Z` | `41` to `5a` | |
| `a` to `z` | `61` to `7a` | the capital letter plus `20` |
| `~` | `7e` | the last one that is printable |
| newline | `0a` | what `\n` stands for |

Below `20` are control codes. They don't show anything, and some make a terminal beep, or jump around. Above `7e` there is no ASCII character that you could see.

Mind the difference between a digit and its number: the character `'5'` is the byte `35`, and the number 5 is the byte `05`. Because the digits are neighbours in the list, `c - '0'` turns one into the other. You will need that in the tutorial.

What about `é` or `ü`? Linux uses an extended system called **UTF-8**, in which such letters take two or more bytes, all of them `80` or above. So the length of a text in bytes can be larger than the number of its letters.

**On paper.** Write down the bytes of `hi`. `h` is the eighth letter of the alphabet, and `a` is `61`.

## Two columns

A **hexdump** shows the same bytes twice. On the left as hex, on the right as text, with a dot for everything that isn't printable. The Pi has a tool for it, called `od`:

```text
$ printf '\x07\x01\x2c\x8d\xff\x38\x05porch' | od -A x -t x1z
000000 07 01 2c 8d ff 38 05 70 6f 72 63 68              >..,..8.porch<
00000c
```

`-A x` asks for the positions in hex, `-t x1` for one byte at a time in hex, and the `z` for the text column.

The first number in a line is the **offset**, the position of its first byte. A line has 16 bytes, so the offsets go 0, 10, 20 in hex. That is practical: the last digit of a position is the column. Byte `0x12` is in the line `000010`, two places in.

Now look at the text column. `2c` shows up as a comma and `38` as the digit 8. They aren't text. They are a part of the number 300 and a part of a temperature. The dump can't know that. `porch` really is text. **Remember:** a dump shows both readings, and only the format tells you which is meant.

## See it in C++

`demos/text_bytes.cpp` makes the two columns, one byte per line:

```cpp
// Every byte twice: as hex, and as the character it would be if it were text.
//   text_bytes           the porch report with a name behind it
//   text_bytes "hi C"    your own text
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

// The sixteen hex digits in order, so that a nibble can be used as the index.
constexpr std::string_view digits = "0123456789abcdef";

std::string to_hex(std::uint8_t b) {
  std::string text;
  text += digits[b >> 4];
  text += digits[b & 0x0F];
  return text;
}

char printable(std::uint8_t b) {
  const bool shows_something = b >= 0x20 && b <= 0x7E;  // from the space to the tilde
  return shows_something ? static_cast<char>(b) : '.';
}

int main(int argc, char** argv) {
  std::vector<std::uint8_t> bytes{0x07, 0x01, 0x2C, 0x8D, 0xFF, 0x38, 0x05, 'p', 'o', 'r', 'c', 'h'};
  if (argc == 2) {
    const std::string_view text = argv[1];
    bytes.assign(text.begin(), text.end());
  }
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    std::cout << std::setw(3) << i << "   " << to_hex(bytes[i]) << "   " << printable(bytes[i]) << "\n";
  }
  return 0;
}
```

- `digits` is the list of all sixteen hex digits, in order. A nibble is a number from 0 to 15, so it can be the index: `digits[b >> 4]` is the left digit, `digits[b & 0x0F]` the right one. No stream, and no setting that you have to switch back.
- `printable` checks **both** ends, `0x20` and `0x7E`.
- `b` is a `std::uint8_t`. With a plain `char` on a PC, `b` could be negative. `b >> 4` stays negative then (lesson 5), and so would the index be.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m04/text_bytes
  0   07   .
  1   01   .
  2   2c   ,
  3   8d   .
  4   ff   .
  5   38   8
  6   05   .
  7   70   p
  8   6f   o
  9   72   r
 10   63   c
 11   68   h
pi@sentinel:~/course/code $ ./build/m04/text_bytes "é1"
  0   c3   .
  1   a9   .
  2   31   1
```

One letter, two bytes, two dots. And the character `1` is `31`, not `01`.

In the lab you write a `hexdump` that puts 16 of these into one line. You will use it in nearly every later module. When a protocol doesn't work, the first question is always: what did they really send?

> **Common mistake:** Printing received bytes straight to the terminal. Most do nothing, but there are sequences that change its colours, clear the screen, or worse. If your terminal ever shows only rubbish, type `reset` and press Enter. A dump is safe, because it prints dots for all of these. A received **name** deserves the same care: it looks like text, but a stranger has chosen its bytes. The program of the lab sends it through such a filter before it prints it.

> **Coming from C#:** `Convert.ToHexString(bytes)` gives you the hex half in one call. C++ has nothing so handy, so you build it once and keep it.

> **Pi 4B limit:** The Pi's own sensor file is text. The temperature travels as five digits and a newline, 6 bytes for one number. The porch report sends its temperature in 2. Text is easier to read, and binary is smaller. On a slow radio link that decides.

> **On the bench:** Look at that file: `od -A x -t x1z /sys/class/thermal/thermal_zone0/temp`. When we ran it, it showed `33 35 30 35 30 0a`. Read your own number from the hex column, without looking at the right-hand side.

## Check yourself

1. In a dump with 16 bytes per line, which byte is the first one in the line `0030`?

<details><summary>Answer</summary>The offset is hex: <code>0x30</code> is 48. It is byte number 48, counting from 0, so there are 48 bytes before it.</details>

2. The bytes of a field are `31 32`. The format says "a big-endian number of 16 bits". Is the value 12?

<details><summary>Answer</summary>No. It is <code>0x3132</code> = 12,594. The two bytes would be the text <code>12</code>, but the format says number.</details>

3. Why does the test in `printable` need its upper limit, when all letters are above the lower one?

<details><summary>Answer</summary>Because of <code>7f</code> to <code>ff</code>. They are above <code>0x20</code> as well, and they are not printable ASCII. Without the limit, raw bytes would go to your terminal.</details>

## Recap

- Text is bytes with an agreed list. The digit `'5'` is the byte `35`.
- A hexdump shows every byte as hex and, if it is printable, as a character. The offset is hex too.
- The dump doesn't know what is text. The format does.

`porch` has five letters, and in the dump you can see where it ends. A program can't see that. It has to be told, and it may be told a lie.
