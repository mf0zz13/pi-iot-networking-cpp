# A struct is not a message

**Where we are.** You can take a message apart and put it together, field by field, with shifts (lessons 3 and 7). Now for the shortcut that everybody thinks of. A struct with the right fields lies in memory as a row of bytes. Module 03 sent one through a pipe, bytes and all. Why not send it to another machine the same way? This lesson looks at what those bytes really are.

## A suitcase is not a list

You move house, and a friend asks what you own. You could write a list. Or you send the packed suitcase and say: "it's all in there". That works only if your friend packs exactly as you do. And you had better remember what else is in the side pockets.

A struct is packed by the compiler, for the convenience of the processor. Nobody asked the other end.

## What the compiler packs

Here is our report as a struct:

```cpp
struct Report {
  std::uint8_t node;
  std::uint16_t number;
  std::uint8_t status;
  std::int16_t temperature;
};
```

1 + 2 + 1 + 2 = 6 bytes, you would think. But processors like to find a 16-bit number at an even position, a 32-bit number at a multiple of four, and so on.

> **Key term — alignment:** the rule that a value of a type starts only at certain positions, such as the even ones.

> **Key term — padding:** the unused bytes that the compiler puts between the fields, so that each of them is aligned.

```text
 position   0      1      2      3      4      5      6      7
         +------+------+------+------+------+------+------+------+
 struct  | node | gap  |   number    |status| gap  | temperature |
         +------+------+------+------+------+------+------+------+

         +------+------+------+------+------+------+
 message | node |   number    |status| temperature |
         +------+------+------+------+------+------+
```

You can ask the compiler where it put things. `sizeof(Report)` is the size of the whole struct, with the gaps. `offsetof(Report, number)`, from `<cstddef>`, is the distance in bytes from the start of the struct to the field `number`. It takes the name of a type and the name of one of its fields, and gives a number of type `std::size_t`.

## See it in C++

`demos/struct_trap.cpp` asks these questions, and then looks at the real bytes:

```cpp
// Why the memory of a struct is not a message.
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <iostream>

struct Report {
  std::uint8_t node;
  std::uint16_t number;
  std::uint8_t status;
  std::int16_t temperature;
};

int main() {
  std::cout << "bytes we designed:  6\n";
  std::cout << "sizeof(Report):     " << sizeof(Report) << "\n";
  std::cout << "node at             " << offsetof(Report, node) << "\n";
  std::cout << "number at           " << offsetof(Report, number) << "\n";
  std::cout << "status at           " << offsetof(Report, status) << "\n";
  std::cout << "temperature at      " << offsetof(Report, temperature) << "\n\n";

  Report report;
  std::memset(&report, 0xEE, sizeof report);   // as if this memory had been used before
  report.node = 7;
  report.number = 300;
  report.status = 0x8D;
  report.temperature = -200;

  std::array<std::uint8_t, sizeof(Report)> raw{};
  std::memcpy(raw.data(), &report, sizeof report);
  std::cout << "the struct's bytes:" << std::hex << std::setfill('0');
  for (const std::uint8_t b : raw) std::cout << " " << std::setw(2) << int{b};
  std::cout << "\nthe message:        07 01 2c 8d ff 38\n";
  return 0;
}
```

- `std::memset(address, value, count)` from `<cstring>` fills memory with one byte value. We fill the struct with `ee` first, as if this memory had been used before. Any byte that is still `ee` at the end was never written.
- Then all four fields get their values from your sheet.
- `std::memcpy`, from lesson 7, copies the struct's bytes into an array that we can print.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m04/struct_trap
bytes we designed:  6
sizeof(Report):     8
node at             0
number at           2
status at           4
temperature at      6

the struct's bytes: 07 ee 2c 01 8d ee 38 ff
the message:        07 01 2c 8d ff 38
```

Hold the last two lines against each other, and count the problems:

1. **The size is wrong.** 8 bytes, not 6. The gaps are at positions 1 and 5. Another compiler or processor may place them differently.
2. **The byte order is wrong.** `2c 01` and `38 ff` lie as the Pi likes them, little-endian.
3. **It leaks.** The two `ee` are whatever was in this memory before. In a real program that could be a piece of a password, and you would be sending it to strangers.

Written field by field, the message has none of these problems. Each field goes to its own place. The two bytes of a 16-bit number change their order on the way, and the gaps are never sent.

```visual
file: gaps-stay.html
caption: Follow the two bytes of number, and watch which cards never leave.
text: Above are the 8 bytes of the struct in the Pi's memory, at the positions 0 to 7: 07 is node, ee is a gap, 2c 01 is number, 8d is status, ee is the second gap, 38 ff is temperature. Below are the 6 empty places of the message. In each step one field is written. A byte that has been written gets a green tick, and it stays in the struct.
  Step 1: node, a single byte, goes to place 0.
  Step 2: the two bytes of number cross. 01, the more significant one, goes to place 1, and 2c goes to place 2. The gap before them is not sent. So far, that is 1 gap.
  Step 3: status, a single byte again, goes to place 3.
  Step 4: the two bytes of temperature cross as well. ff goes to place 4 and 38 to place 5.
  Now the message is 07 01 2c 8d ff 38, 6 of 6 bytes. In the struct all bytes have a tick except the two ee: 2 gaps that are never sent.
```

The way back is no better. Some programs take the address of the received bytes and tell the compiler "treat this as a `Report*`". That breaks C++'s own rules: there is no `Report` at that address, and the bytes may start at a position where none is allowed to be. And if only three bytes have arrived, nothing stops the program from reading eight.

| | Copy the struct | Field by field, with shifts |
|---|---|---|
| Size | the compiler decides | you decide |
| Byte order | the processor decides | you decide |
| Gaps | carry old memory | there are none |
| Message too short | is not noticed | you can check at each step |

So why was the pipe in module 03 all right? There, both ends are the same program. The same compiler packed the struct and unpacked it, on the same processor, in the same minute. No byte ever left the house. Take one of these away, and you need a message.

> **Key term — serialising:** turning values into an agreed row of bytes. The way back is called **parsing** or **decoding**.

> **Common mistake:** Curing the first problem and believing that all are cured. GCC can leave out the padding, with an attribute called `packed`. Then the size is 6. The byte order is still the processor's, and a message that is too short is still not noticed.

> **Coming from C#:** You may know `[StructLayout(LayoutKind.Sequential, Pack = 1)]`. That is the same cure with the same limits.

> **Pi 4B limit:** You could argue that a Pi talking to a Pi has the same processor and the same compiler, and that is even true for a while. But your device will talk to a laptop, to a server and to a small chip on the breadboard. The temperature sensor in module 05 sends its number big-endian, and it has never heard of your struct.

> **On the bench:** Copy the demo to `~/bench` and change the order of the fields: `node`, `status`, `number`, `temperature`. Predict `sizeof` and the four offsets, then compile it as in lesson 7 and run it. (6, and 0, 1, 2, 4: there is no gap any more. The byte order is as wrong as before.)

## Check yourself

1. A struct has a `std::uint8_t` and then a `std::uint32_t`. What do you expect for the offset of the second field, and for `sizeof`?

<details><summary>Answer</summary>4 and 8. A 32-bit number starts at a multiple of four, so there is a gap of three bytes.</details>

2. A struct has two `std::uint8_t` fields and nothing else. It has no gaps and no byte order. Is it safe to point it at received bytes now?

<details><summary>Answer</summary>Two of the problems are gone. But one byte may have arrived and not two, and nobody checks that. And the next person who adds a 16-bit field brings the other problems back.</details>

3. In the tutorial you will use a struct called `Report` as well, and it is fine there. What is the difference?

<details><summary>Answer</summary>There the struct only holds the <em>values</em>, after decoding. Each field is filled by its own shift. Nobody sends the struct's memory.</details>

## Recap

- The compiler leaves gaps in a struct. `sizeof` and `offsetof` show them.
- A struct's memory has the wrong size, the processor's byte order, and gaps that leak.
- Structs hold values. Messages are written byte by byte.

All fields so far were numbers. The next message has a name in it, and a name is text. What are its bytes?
