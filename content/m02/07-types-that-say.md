# Types that say what may come back

**Where we are.** In lesson 6 you cut a clean piece out of a text without copying it. Now it should become a number, and it may not be one. In module 01 `whole_number` returned a `bool` and put the number into a second parameter. Nobody was forced to look at the `bool`. This lesson puts "there may be nothing", and "how large it can be", into the type.

## An empty box is not a zero

You order a thermometer reading by post. An empty box arrives. You wouldn't write down "0 degrees". But a function that returns an `int` has no empty box: whatever it returns looks like a reading.

> **Key term — std::optional<T>:** from `<optional>`: a box that holds either one `T` or nothing.

| You write | It means |
|---|---|
| `return value;` | the box with a value in it |
| `return std::nullopt;` | the empty box |
| `if (result)` | is there something in it? |
| `result.has_value()` | the same question, answered with `true` or `false` |
| `*result` | the value inside |

The caller sees in the signature that there may be nothing, and has to open the box to get at the number.

> **Common mistake:** Reading `*result` without asking first. For an empty box that is undefined behaviour, and the compiler doesn't stop you. And mind what the question is: `if (result)` asks "is there something?", not "is it different from zero?". A box with a 0 in it counts as true, and so does its `has_value()`.

So now there are two ways to say "that did not work". This course uses them like this:

| Situation | Tool |
|---|---|
| Something failed that should work, and the caller probably can't go on | throw an exception (lesson 3) |
| "Nothing" is an ordinary answer | return a `std::optional` |

A sensor file that can't be opened is the first case. A text that is no number, or a question whether a new message has arrived, is the second.

## A number that says how large it can be

`int` has 32 bits on the Pi, but the language promises only 16. `long` has 64 bits on your Pi and 32 on Windows. When the range matters, write it down. These types are in `<cstdint>`:

| Type | Bits | Range | In C# |
|---|---|---|---|
| `std::uint8_t` | 8 | 0 to 255: one byte | `byte` |
| `std::uint16_t` | 16 | 0 to 65,535 | `ushort` |
| `std::int32_t` | 32 | about ±2.1 billion | `int` |
| `std::int64_t` | 64 | about ±9 × 10¹⁸ | `long` |

> **Pi 4B limit:** Is a `char` a number with a sign? On most PCs it is, on your Pi it is not. The demo keeps the byte 200 in a `char` and prints it as a number: 200 on the Pi. A PC with an Intel or AMD processor would normally print -56. A test such as `if (c < 0)` can work on your laptop and never be true on the Pi. Use `char` for text. For bytes that are numbers, use `std::uint8_t`; module 04 takes them apart.

## See it in C++

`demos/maybe_number.cpp` tries to read each of its arguments as a number:

```cpp
// A result that may be missing, and a number that says how large it can be.
//   maybe_number TEXT...
#include <charconv>
#include <cstdint>
#include <iostream>
#include <optional>
#include <string_view>

// The whole text must be one number that fits into 32 bits. Otherwise: nothing.
std::optional<std::int32_t> parse_number(std::string_view text) {
  std::int32_t value = 0;
  const char* end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, value);
  if (result.ec != std::errc{} || result.ptr != end) return std::nullopt;
  return value;
}

int main(int argc, char** argv) {
  for (int i = 1; i < argc; ++i) {
    const std::optional<std::int32_t> number = parse_number(argv[i]);
    std::cout << "'" << argv[i] << "': ";
    if (number) {
      std::cout << "the number " << *number << "\n";
    } else {
      std::cout << "nothing\n";
    }
  }
  const char c = static_cast<char>(200);
  std::cout << "the byte 200, kept in a char, is " << static_cast<int>(c) << " here\n";
  return 0;
}
```

- The signature says it all: give me a text to look at, and you may get a 32-bit number.
- The middle is `whole_number` from module 01. `result.ec` reports an error, and `result.ptr` is the place where the reading stopped. If that is not the end, something stood behind the number.
- `std::from_chars` looks at the type of `value`. With an `std::int32_t`, a number that doesn't fit is an error, not a wrong value.
- It wants a start and an end, not a C string. That is why it works with a view.

## Run it

```text
$ ./build/m02/maybe_number 48212 0 "48 C" 3000000000 -5 +5 ""
'48212': the number 48212
'0': the number 0
'48 C': nothing
'3000000000': nothing
'-5': the number -5
'+5': nothing
'': nothing
the byte 200, kept in a char, is 200 here
```

Three of these answers deserve a second look:

- `0` is a number. An `int` that uses 0 for "failed" could not tell it from `oops`.
- `3000000000` is a fine number, but too large for `std::int32_t`. That type needs one of its 32 bits for the sign.
- `+5` is refused. `std::from_chars` knows the minus sign and no plus. It doesn't skip spaces at the front either. That is why you trim first.

> **Coming from C#:** `std::optional<std::int32_t>` is close to `int?`, and `parse_number` to `int.TryParse`. One difference: `.Value` on an empty `int?` throws. `*number` on an empty optional does not, it is undefined behaviour. If you want the exception, C++ has it as `number.value()`.

> **On the bench:** Give it the real sensor: `./build/m02/maybe_number "$(cat /sys/class/thermal/thermal_zone0/temp)"`. The shell runs the command in `$(…)` and puts its output there. It also cuts off the newline at the end, so you get a number.

## Check yourself

1. `std::optional<std::int32_t> t = parse_number("0"); if (t) …`. Does the body of the `if` run?

<details><summary>Answer</summary>Yes. The box holds a value, and the value is 0. The question is whether there is something in it.</details>

2. A function reads the next line from a file. At the end of the file there is no more line. Exception or optional?

<details><summary>Answer</summary>Optional. Every file ends, so "no more line" is an ordinary answer. If the reading itself fails, because the card is damaged for example, that is an exception. One function can do both.</details>

3. You count seconds since 1970 in an `std::int32_t`. What happens in January 2038?

<details><summary>Answer</summary>The count passes 2,147,483,647, the end of the type. One more second is an overflow, which is undefined behaviour in a plain addition. Times belong in an <code>std::int64_t</code>.</details>

## Recap

- `std::optional` is a box that may be empty. Ask before you open it.
- Exceptions are for "this should have worked", optionals for "nothing is a normal answer".
- Fixed-width types say how large a number can be, on every machine.

You have now written `trim` in one program and `parse_number` in another. The next program needs both, and copying them a third time is not a plan.
