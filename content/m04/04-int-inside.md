# C++ calculates in int

**Where we are.** In lessons 2 and 3 you took bits apart and put them together, always in an `unsigned`, which has room for 32 of them. Received bytes come as `std::uint8_t`. The same operators work on them, but the results have a size and sometimes a sign that you didn't ask for. This lesson shows where they come from.

## The box and the sheet of paper

A form has a box with room for two digits. You don't calculate inside the box. You take a large sheet of paper, where there is room, and copy the result into the box at the end. Whether it fits is your business.

C++ does the same with its small types. Before it calculates with a `std::uint8_t` or `std::uint16_t`, it turns the value into an `int`.

> **Key term — integer promotion:** the automatic step from a small whole-number type to `int` before a calculation. The value stays the same, the type doesn't.

That is the first step, and it concerns small types only. The result's type depends on the operator as well:

- **`+`, `-`, `&`, `|`, `^` and comparisons** need the same type on both sides. If an `int` meets an `unsigned`, the `int` is turned into an `unsigned`.
- **A shift** looks at its left side only. The distance on the right changes nothing.

With a `std::uint8_t` called `b`:

| Expression | Type of the result | Why |
|---|---|---|
| `b + 1` | `int` | `b` is promoted, and `1` is an `int` |
| `b + 1u` | `unsigned` | `1u` is an `unsigned`, and `b` follows |
| `b << 8u` | `int` | only the left side counts, and `b` is promoted |
| `1u << 8` | `unsigned` | the left side is an `unsigned` |

This is why masks begin with `1u`. On the Pi, `1 << 31` puts the 1 into the sign of an `int`, and gives −2147483648. `1u << 31` has no sign to hit, and gives 2147483648.

An `int` on the Pi has 32 bits, as on a PC, and one of them is for the sign. Most of the time promotion helps you: `b << 8` doesn't lose anything, because there is room above. In three places it surprises people.

## Surprise 1: `~` fills 32 bits

Take the status byte `0x0b`. Turned inside out, it should be `0xf4`. But `~` gets an `int`, and turns all 32 bits:

```text
  status   0b                            0000 1011
  as int   0000 0000 0000 0000 0000 0000 0000 1011
  ~        1111 1111 1111 1111 1111 1111 1111 0100
           fffffff4
```

So a byte turned inside out is never equal to `0xf4`. The cure is to ask for a byte: `static_cast<std::uint8_t>(~status)` keeps the lowest eight bits.

For `status &= ~alarm` you don't have to do anything. The upper bits of `status` are 0, and `&` keeps them 0.

## Surprise 2: the shift comes before the widening

You want to put the byte `0x80` into the fourth place of a 64-bit number:

```cpp
const std::uint64_t value = top << 24;   // top is a std::uint8_t
```

C++ works from the inside out. First comes `top << 24`, as an `int`. The top bit of the byte lands in the top bit of the `int`, and that one means "negative". Only then is the result widened to 64 bits. Widening a negative number keeps the minus, so the upper half fills with ones. But a `std::uint64_t` has no sign, and there those ones make a huge number.

The cure is to widen **first**: `std::uint64_t{top} << 24`. A `std::uint8_t` is never negative, so zeros come in above it. Then the shift happens in 64 bits, and no sign is involved.

```visual
file: widen-first.html
caption: The same two actions in a different order. Try both, and compare the upper half.
text: Eight places in a row stand for the eight bytes of a 64-bit number, the most significant one at the left: four for the upper half and four for the lower half. At the start only the place at the far right is filled, with the byte 80, a std::uint8_t. Fields show the type, the value in hex, and whether the number is negative. You choose one of the two expressions.
  top << 24, step 1: C++ turns the byte into an int, which has 32 bits on the Pi. The lower half is 00 00 00 80, and the number is not negative.
  Step 2: the shift by 24 moves all four bytes of the int three places to the left. The three 00 in front fall off at the left edge of the lower half, three new 00 come in from the right, and 80 is in the first place: 80 00 00 00. Its top bit is now the sign of the int, and the number is negative.
  Step 3: only now is it widened to 64 bits. The number was negative, so the four bytes of the upper half become ff, all ones. A std::uint64_t has no sign, so the result is not negative any more. It is a huge number, ffffffff80000000.
  std::uint64_t{top} << 24, step 1: the byte is widened first. A std::uint8_t is never negative, so all seven places above it become 00.
  Step 2: the shift by 24 moves all eight bytes three places to the left, and 80 lands in the same place as before. This time only zeros move into the upper half. It is still 00 00 00 00, and the result is 80000000.
  The lower half ends the same both times. The upper half shows whether the number was an int during the shift.
```

## Surprise 3: shifting too far

A 32-bit number has places 0 to 31. What is `1u << 32`? You might expect 0, with the 1 fallen off the end. C++ says: undefined behaviour. As in module 01, that means that the language promises nothing at all.

This isn't a corner case. `(1u << n) - 1` from lesson 3 makes a mask of n bits. For n = 32 it is exactly this shift. If n can reach the width of the type, calculate in a wider one: `(std::uint64_t{1} << n) - 1`.

## See it in C++

```cpp
// C++ does not calculate with bytes. It turns them into int first, and that shows in three places.
//   int_inside [WIDTH]     WIDTH: how far to shift in the third part (default 31)
#include <charconv>
#include <cstdint>
#include <iostream>
#include <string_view>

int main(int argc, char** argv) {
  unsigned width = 31;
  if (argc == 2) {
    const std::string_view text = argv[1];
    const char* end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, width);
    if (result.ec != std::errc{} || result.ptr != end) {
      std::cerr << "int_inside: '" << text << "' is not a whole number\n";
      return 1;
    }
  }
  std::cout << std::hex << std::boolalpha;

  // 1. Turning a byte inside out
  const std::uint8_t status = 0x0B;
  std::cout << "status has " << sizeof status << " byte, ~status has " << sizeof(~status) << "\n";
  std::cout << "~status               " << ~status << "\n";
  std::cout << "cast back to a byte   " << int{static_cast<std::uint8_t>(~status)} << "\n";
  const int inverted = ~status;
  std::cout << "equal to 0xF4         " << (inverted == 0xF4) << "\n\n";

  // 2. Moving a byte to the top of a larger number
  const std::uint8_t top = 0x80;
  const std::uint64_t too_late = top << 24;
  const std::uint64_t in_time = std::uint64_t{top} << 24;
  std::cout << "top << 24                 " << too_late << "\n";
  std::cout << "std::uint64_t{top} << 24  " << in_time << "\n\n";

  // 3. Shifting by the whole width or more
  std::cout << "1u << " << std::dec << width << std::hex << " is " << (1u << width) << "\n";
  return 0;
}
```

- `sizeof` works on an expression too. It tells you the size of the result's type.
- The two lines with `<< 24` differ in one thing: when the byte becomes 64 bits wide.
- `width` comes from the command line, so the compiler can't know it. We need that for the third surprise. The program refuses anything that is not a whole number, but it lets 32 and 33 through on purpose.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m04/int_inside
status has 1 byte, ~status has 4
~status               fffffff4
cast back to a byte   f4
equal to 0xF4         false

top << 24                 ffffffff80000000
std::uint64_t{top} << 24  80000000

1u << 31 is 80000000
```

`~status` has four bytes, and `ffffffff80000000` in place of `80000000` is a very large number, or a negative one, depending on who reads it. No tool complains about either. Every step is allowed. It isn't what you meant.

Now the third surprise:

```text
pi@sentinel:~/course/code $ ./build/m04/int_inside 32 | tail -1
1u << 32 is 1
```

(`tail -1` shows only the last line.) The result is 1. The Pi's processor uses only the lowest five bits of the distance, and those of 32 are all 0, so it didn't shift at all. But don't learn that as a rule. We wrote `1u << 32` directly into a program, where the compiler could work it out by itself. It warned, and that program printed **0**. Same Pi, same expression, two answers. That is what "undefined" looks like.

UBSan, from module 01, finds it:

```text
pi@sentinel:~/course/code $ mkdir -p ~/bench
pi@sentinel:~/course/code $ g++ -std=c++20 -g -fsanitize=undefined \
    m04-bytes/demos/int_inside.cpp -o ~/bench/int_inside
pi@sentinel:~/course/code $ ~/bench/int_inside 32
status has 1 byte, ~status has 4
…
m04-bytes/demos/int_inside.cpp:37:75: runtime error: shift
  exponent 32 is too large for 32-bit type 'unsigned int'
1u << 32 is 1
```

(Shortened, and the message is wrapped. It appears when the program reaches that shift, just before the last line.) `SAN=1 ./check.sh 04` runs your lab with this check.

> **Common mistake:** Curing these with casts everywhere, until the compiler is quiet. Two casts are enough, and each has its place. Widen **before** you shift up. Cast back to `std::uint8_t` **when you store** a byte.

> **Coming from C#:** C# promotes bytes to `int` as well, but refuses `byte b = x + y;` without a cast. C++ accepts it and cuts off the upper bits, usually without a word. The explicit `static_cast` tells the next reader that the cut is intended. And C# defines `1 << 32`: it is 1, always.

> **Pi 4B limit:** The Pi's processor holds a 64-bit number in one register and shifts it in one step, so there is little to save by calculating small. When a number is put together from bytes, do it in a `std::uint64_t` and cut it to size at the end.

> **On the bench:** Run `./build/m04/int_inside 33`, but predict the last line first, from what you know about the lowest five bits. Then remember that you may not rely on it.

## Check yourself

1. `std::uint8_t a = 200, b = 100;` What is the value of `a + b`, and what is stored by `std::uint8_t sum = a + b;`?

<details><summary>Answer</summary><code>a + b</code> is 300, calculated as an <code>int</code>. A byte can't hold that. 300 is <code>0x12c</code>, and the lowest eight bits, <code>0x2c</code>, are stored: 44.</details>

2. Four bytes shall become one `std::uint32_t`. Somebody writes `b0 << 24 | b1 << 16 | b2 << 8 | b3` and stores the result in a `std::uint32_t`. Is the result right?

<details><summary>Answer</summary>Yes, in C++20. The <code>int</code> may be negative on the way, but it has 32 bits, and they are the right ones. Store it in a <code>std::uint64_t</code>, and the ones come in from above. Code that is right only for one size is a trap for whoever changes it.</details>

3. Why doesn't `x >> 3` need a cast before it, for a `std::uint8_t`?

<details><summary>Answer</summary>The value becomes an <code>int</code>, which is never negative here, because a byte is 0 to 255. Shifting down makes it smaller, so nothing reaches the sign.</details>

## Recap

- Before it calculates, C++ turns small types into `int`: 32 bits with a sign. An `unsigned` on the other side makes the result `unsigned`, but in a shift only the left side counts.
- Widen first, then shift up. Cast back to a byte when you store one.
- A shift by the full width or more is undefined, not 0.

"One of the bits is for the sign" has come up twice now. The last two bytes of the porch report are a temperature below zero, so it is time to look at that bit.
