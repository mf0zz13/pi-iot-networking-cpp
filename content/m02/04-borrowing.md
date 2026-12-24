# Borrowing without owning: span, string_view and optional

**Where we are.** Lessons 2 and 3 gave every descriptor and every file one owner. Now look at the other side. `read` fills a buffer, a parser looks at a text. They need access for the length of one call and own nothing. This lesson makes that visible in the function's signature.

## Reading a library book

You read a library book without buying it. Two rules apply. You do not throw it away when you are finished, and you cannot go on reading after the library has taken it back. Borrowing in C++ has the same two rules: never release what you borrowed, and never outlive the owner.

For descriptors, the parameter type says which it is. `UniqueFd` below is the movable descriptor owner that you write in this module's lab:

| Signature | Reads as |
|---|---|
| `void log_to(int fd)` | I borrow the descriptor. You still close it. |
| `void log_to(UniqueFd fd)` | I take it over. (You must move it in.) |
| `UniqueFd open_log()` | I give it to you. Now you are the owner. |

A plain `int fd` parameter always means "borrowed" from here on.

## Borrowing bytes: std::span

In module 01 you passed a pointer and a size, as in `write_all(fd, data, size)`. Nothing kept the two together. Swap two arguments, or pass the wrong size, and the compiler stays silent.

> **Key term — std::span:** a small object holding an address and a number of elements. It *views* elements that somebody else owns.

```text
 std::array<uint8_t, 64> buffer        the owner
 +----+----+----+----+----+----+----+------- - -
 | '4'| '8'| '2'| '1'| '2'|'\n'|  0 |  0 ...
 +----+----+----+----+----+----+----+------- - -
   ^                        ^
   |<------- 6 bytes ------>|
   std::span: [address, 6]             a view
```

One function with a `span` parameter accepts a `std::array`, a `std::vector` or a part of either. `span.first(n)` gives the first `n` elements as a new view, without copying. `std::span<const T>` promises to look and not to write.

`std::array<T, N>` is a built-in array with a fixed size that behaves like a proper object: it knows its `size()`, and it can be copied.

## Borrowing text: std::string_view

`std::string_view` is the same idea for characters you only read. It accepts a `std::string` or a text in quotes, copies nothing, and can be made smaller: `remove_prefix(1)` moves its beginning one character on. The text itself is untouched.

> **Common mistake:** Passing `view.data()` to a function that expects text ending in `'\0'`, such as `open`. A view may stop in the middle of a longer text, so there may be no `'\0'` at its end. For a path, use a `std::string` and `.c_str()`.

## Integers of a known size

`int` has 32 bits on the Pi, but the language only promises at least 16. And is `char` a negative number or not? On your laptop it can be negative. On the Pi's ARM processor it cannot. For bytes and for values with a known range, write what you mean, using the types from `<cstdint>`:

| Type | Bits | Range |
|---|---|---|
| `std::uint8_t` | 8 | 0 to 255: one byte |
| `std::uint16_t` | 16 | 0 to 65,535 |
| `std::int32_t` | 32 | about ±2.1 billion |
| `std::int64_t` | 64 | very large: time in milliseconds |

> **Coming from C#:** These are `byte`, `ushort`, `int` and `long`. Beware of the C++ names without numbers: `long` has 64 bits on your Pi, but only 32 on Windows.

> **Pi 4B limit:** `char` is unsigned on the Pi and signed on most PCs. A test like `if (c < 0)` can work on your laptop and never be true on the Pi. Bytes are `std::uint8_t` in this course, and the question disappears. Module 04 takes bytes apart properly.

## A result that may be missing: std::optional

What should a parser return for the text `oops`? Zero is wrong, because zero is a temperature. `std::optional<T>` holds either a `T` or nothing. Return a value, or return `std::nullopt`. The caller tests it with `if (result)` and reads it with `*result`.

> **Common mistake:** Reading `*result` without testing. For an empty optional that is a bug the compiler does not catch. And `if (result)` asks "is there a value?", not "is it non-zero?": an optional that holds 0 counts as true.

So there are now two ways to say "it did not work". This course uses them as follows:

| Situation | Tool |
|---|---|
| Something failed that should work; the caller probably cannot go on | throw an exception |
| No answer is a normal answer | return a `std::optional` |

## See it in C++

`demos/borrow.cpp` reads a small text from standard input and prints the number in it:

```cpp
// Functions that look at somebody else's memory without owning it or copying it.
//   borrow < FILE     prints the number stored in FILE
#include <unistd.h>
#include <array>
#include <cerrno>
#include <charconv>
#include <cstdint>
#include <iostream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>

// Fills `into` from fd. Borrows both: it closes nothing and frees nothing.
std::size_t read_some(int fd, std::span<std::uint8_t> into) {
  const ssize_t got = read(fd, into.data(), into.size());
  if (got < 0) throw std::system_error(errno, std::generic_category(), "read");
  return static_cast<std::size_t>(got);
}

// Works for an array, a vector or part of either. const: it may look but not write.
int count_newlines(std::span<const std::uint8_t> bytes) {
  int count = 0;
  for (const std::uint8_t b : bytes) {
    if (b == '\n') ++count;
  }
  return count;
}

// Moves the two ends of the view inwards. No character is copied or changed.
std::string_view trim(std::string_view text) {
  while (!text.empty() && (text.front() == ' ' || text.front() == '\n')) text.remove_prefix(1);
  while (!text.empty() && (text.back() == ' ' || text.back() == '\n')) text.remove_suffix(1);
  return text;
}

// The whole text must be one number that fits in 32 bits. Otherwise: nothing.
std::optional<std::int32_t> parse_number(std::string_view text) {
  std::int32_t value = 0;
  const char* end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, value);
  if (result.ec != std::errc{} || result.ptr != end) return std::nullopt;
  return value;
}

int run() {
  std::array<std::uint8_t, 64> buffer{};  // run() owns these 64 bytes
  const std::size_t got = read_some(0, buffer);  // descriptor 0 belongs to whoever started us
  const std::span<const std::uint8_t> filled = std::span(buffer).first(got);  // the used part
  std::cout << got << " bytes, " << count_newlines(filled) << " newline(s)\n";

  const std::string text(filled.begin(), filled.end());  // an owning copy, as characters
  const std::string_view trimmed = trim(text);           // a view into that copy
  const std::optional<std::int32_t> number = parse_number(trimmed);
  if (!number) {
    std::cout << "not a number: '" << trimmed << "'\n";
    return 1;
  }
  std::cout << "number: " << *number << "\n";
  return 0;
}

int main() {
  try {
    return run();
  } catch (const std::system_error& e) {
    std::cerr << "borrow: " << e.what() << "\n";
    return 1;
  }
}
```

- `read_some(0, buffer)` passes a `std::array` where a span is expected. The span is made on the spot, with the right size. A wrong size is no longer possible.
- Nobody closes descriptor 0. The shell opened it, so it is borrowed.
- `.first(got)` is the short-read rule from module 01, written as a view: only the first `got` bytes are real.
- `std::string text(filled.begin(), filled.end())` makes an owning copy, turning bytes into characters. We copy once, here, and from then on only views travel.
- `trim` returns a view into the text it was given. That is fine as long as `text` lives, and `text` lives until the end of `run`.
- `std::from_chars`, known from module 01, reports a number that does not fit. `result.ptr` says where it stopped. If that is not the end, there was something after the number.

## Run it

```text
pi@sentinel:~/course/code $ echo 48212 | ./build/m02/borrow
6 bytes, 1 newline(s)
number: 48212
pi@sentinel:~/course/code $ echo "48 C" | ./build/m02/borrow
5 bytes, 1 newline(s)
not a number: '48 C'
pi@sentinel:~/course/code $ echo 3000000000 | ./build/m02/borrow
11 bytes, 1 newline(s)
not a number: '3000000000'
pi@sentinel:~/course/code $ ./build/m02/borrow < /tmp
borrow: read: Is a directory
```

The third text is a number, but not one that fits into 32 bits. Without the check you would get a wrong value and no warning. The last run shows the other tool: a failed `read` is an exception.

## When the owner goes first

A view does not keep its text alive. `demos/dangling_view.cpp` gets this wrong on purpose:

```cpp
// A view that outlives its text. This program has a real memory bug: run it with the sanitizer.
#include <iostream>
#include <string>
#include <string_view>

std::string_view log_name(int day) {
  const std::string name = "/var/tmp/temperature-log-" + std::to_string(day) + ".csv";
  return name;  // the string dies here; the view still points at its characters
}

int main() {
  std::cout << log_name(7) << "\n";
  return 0;
}
```

`name` ends at the closing brace of `log_name`. The view still holds the address of characters that no longer exist. It is said to **dangle**. GCC compiles this without a warning. Run it, and you get garbage, or the right text by luck. AddressSanitizer from module 01 does not rely on luck:

```text
$ g++ -std=c++20 -Wall -Wextra -g -fsanitize=address \
    m02-systems-cpp/demos/dangling_view.cpp -o /tmp/dangling_view
$ /tmp/dangling_view
...
==21510==ERROR: AddressSanitizer: heap-use-after-free on address ...
...
    #3 ... in main m02-systems-cpp/demos/dangling_view.cpp:12
...
freed by thread T0 here:
...
    #7 ... in log_name(int) m02-systems-cpp/demos/dangling_view.cpp:9
```

It names the line that read the text and the line where the string died. The repair is to return a `std::string`: give, don't lend. A good habit is to use views as parameters, and to think twice before you return one or store one in a class.

> **Coming from C#:** In C# a reference keeps its object alive, so this bug cannot happen there. In C++, a reference, a span and a string_view are all promises made by *you* that the owner lives longer.

> **On the bench:** Try the real sensor: `./build/m02/borrow < /sys/class/thermal/thermal_zone0/temp`. Expected on the Pi: `6 bytes, 1 newline(s)` and a number such as `number: 48212`.

## Check yourself

1. A function is declared `void save(int fd, std::string_view line)`. After the call, who closes `fd`, and who owns the text?

<details><summary>Answer</summary>The caller, both times. A plain <code>int fd</code> and a view are both borrowed.</details>

2. `std::optional<int> t = parse(...); if (t) …`: the text was `"0"`. Does the `if` body run?

<details><summary>Answer</summary>Yes. The optional holds a value, and the value is 0. The test asks whether something is there.</details>

3. Is it safe for `trim` to return a `std::string_view`, although `log_name` must not?

<details><summary>Answer</summary>Yes, with care. <code>trim</code> returns a part of the caller's text, which lives on after the call. <code>log_name</code> returns a view of its own local string, which does not.</details>

## Recap

- `std::span` and `std::string_view` are an address plus a length. They own nothing and must not outlive the owner.
- `int fd` as a parameter means borrowed. Taking over or giving away ownership shows in the type.
- `std::optional` is for "no answer is normal", exceptions are for "this should have worked". Fixed-width types say how large a number may be.

You now have small, safe pieces. The last lesson puts pieces where other programs can use them, and adds the two tools still missing for a logger: time, and functions you can hand to other functions.
