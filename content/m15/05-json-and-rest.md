# JSON, and an API that explains itself

**Where we are.** HTTP carries any bytes in its body and does not care what they mean. In module 09 you had to write down the format of every SNP payload yourself. For the web there is a common format that every language can read. This lesson writes it and reads it in C++, and then uses it for the breadboard.

## Text with labels

SNP's telemetry put its values into fixed places. That is compact, but whoever has no specification sees only numbers. JSON is like a parcel with a label on every item:

```text
{"name":"bench","on":true,"temperature":21.5}
```

> **Key term — JSON:** a text format for data. An **object** in braces holds pairs of a key and a value. Keys are always strings in double quotes.

| Value | Looks like | Beware |
|---|---|---|
| string | `"red"` | double quotes only; some characters must be escaped |
| number | `21.5`, `-3`, `1e-07` | no `+`, no leading zero, no "infinity" |
| truth value | `true`, `false` | small letters |
| nothing | `null` | small letters |
| list | `[1,2,3]` | our parser refuses it inside an object |
| object | `{"a":1}` | inside another object: the same |

Space between the pieces means nothing. A comma after the last item is an error, although many people write one.

The course needs only **flat** objects: one level, no lists. Telemetry and commands fit into that, and a flat object can be read into a `std::map<std::string, std::string>`. All values come back as text, and a number exactly as it was written: `1.50` stays `1.50`. The caller decides whether to turn it into an `int` or a `double`. For anything deeper, use a finished library in your own projects.

## Writing: the quotation mark trap

It is tempting to build JSON by gluing strings together. `demos/json_trap.cpp` shows what that does:

```cpp
// Three ways to write broken JSON, and what the correct text looks like.
#include <charconv>
#include <cmath>
#include <iostream>
#include <limits>
#include <string>

std::string glued(const std::string& name) { return "{\"name\":\"" + name + "\",\"on\":false}"; }

// Only the two most important escapes. The lab adds the rest.
std::string escape_quotes(const std::string& text) {
  std::string out;
  for (const char c : text) {
    if (c == '"' || c == '\\') out += '\\';
    out += c;
  }
  return out;
}

std::string number(double value) {
  if (!std::isfinite(value)) return "null";
  char text[32];
  const auto result = std::to_chars(text, text + sizeof text, value);
  return std::string(text, result.ptr);
}

int main() {
  const double nothing = std::numeric_limits<double>::quiet_NaN();   // "not a number"
  const std::string name = R"(shelf 3" left)";
  const std::string hostile = R"(x","on":true,"by":"me)";
  std::cout << "glued:    " << glued(name) << "\n"
            << "glued:    " << glued(hostile) << "\n"
            << "escaped:  " << glued(escape_quotes(name)) << "\n"
            << "escaped:  " << glued(escape_quotes(hostile)) << "\n\n"
            << "to_string: " << std::to_string(21.5) << "  " << std::to_string(0.0000001) << "  "
            << std::to_string(nothing) << "\n"
            << "to_chars:  " << number(21.5) << "  " << number(0.0000001) << "  "
            << number(nothing) << "\n";
}
```

```text
$ ./build/m15/json_trap
glued:    {"name":"shelf 3" left","on":false}
glued:    {"name":"x","on":true,"by":"me","on":false}
escaped:  {"name":"shelf 3\" left","on":false}
escaped:  {"name":"x\",\"on\":true,\"by\":\"me","on":false}

to_string: 21.500000  0.000000  nan
to_chars:  21.5  1e-07  null
```

The first line is broken: the string ends after the `3`. The second is worse. It is correct JSON and says something that you never wrote. This is the header injection of lesson 4 again, with a quotation mark in place of the line end.

The cure is to **escape** such characters: write a backslash in front of them. The complete list for a JSON string is short:

| Character | Written as |
|---|---|
| `"` and `\` | `\"` and `\\` |
| line feed, carriage return, tab | `\n`, `\r`, `\t` |
| any other below `0x20` | `\u00` and two hex digits, such as `\u0001` |

For the two hex digits, use what you know from module 04: `byte >> 4` is the first digit, `byte & 0x0F` the second, and each picks a character from the text `"0123456789abcdef"`. Characters above 127, such as the bytes of `é` or `°`, are copied unchanged.

Numbers have traps of their own. `std::to_string` always writes six decimals, so a small value becomes 0. `std::to_chars` writes the shortest text that reads back as the same number. A sensor that failed may give "not a number", which JSON cannot express, so that becomes `null`.

## Reading: one position that moves forward

To read JSON, you look at one character at a time and decide what must come next. `demos/list_reader.cpp` does it for a list of numbers:

```cpp
// Reads a JSON list of whole numbers, such as [3, 17,42], with one position that only moves
// forward. Each function consumes the piece it is named after, or throws.
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#include "nk/bytes.hpp"

class ListReader {
 public:
  explicit ListReader(std::string_view text) : text_(text) {}

  std::vector<int> list() {
    std::vector<int> result;
    skip_space();
    expect('[');
    skip_space();
    if (!accept(']')) {            // not the empty list, so there is at least one number
      do {
        skip_space();
        result.push_back(number());
        skip_space();
      } while (accept(','));       // a comma promises another number
      expect(']');
    }
    skip_space();
    if (position_ != text_.size()) fail("extra text after the list");
    return result;
  }

 private:
  [[noreturn]] void fail(const std::string& problem) const {
    throw nk::ParseError(problem + " at position " + std::to_string(position_));
  }
  char peek() const { return position_ < text_.size() ? text_[position_] : '\0'; }
  bool accept(char wanted) {       // optional: consume it if it is there
    if (peek() != wanted) return false;
    ++position_;
    return true;
  }
  void expect(char wanted) {       // required
    if (!accept(wanted)) fail(std::string("expected '") + wanted + "'");
  }
  void skip_space() {
    while (accept(' ')) {}
  }
  int number() {
    int value = 0;
    int digits = 0;
    while (peek() >= '0' && peek() <= '9') {
      if (++digits > 6) fail("number too long");
      value = value * 10 + (text_[position_++] - '0');
    }
    if (digits == 0) fail("expected a number");
    return value;
  }

  std::string_view text_;
  std::size_t position_ = 0;
};

int main() {
  for (const char* text : {"[3, 17,42]", " [ ] ", "[3, 17", "[3, ]", "[3 17]", "[3] 17", "3"}) {
    std::cout << text << "\n    ";
    try {
      const std::vector<int> numbers = ListReader(text).list();
      std::cout << numbers.size() << " numbers:";
      for (const int n : numbers) std::cout << " " << n;
      std::cout << "\n";
    } catch (const nk::ParseError& problem) {
      std::cout << problem.what() << "\n";
    }
  }
}
```

The four small functions at the bottom do the work:

- `peek()` looks at the next character without consuming it.
- `accept(c)` consumes `c` if it is there, and says whether it was. Use it when there is a choice.
- `expect(c)` consumes `c` or throws. Use it when there is no choice.
- `skip_space()` goes before and after every piece.

With them, `list()` reads almost like the rule it implements: a bracket, numbers separated by commas, a bracket, then nothing. The `do … while (accept(','))` loop says "after a comma another number **must** follow". That is why `[3, ]` is refused without a special check.

```text
$ ./build/m15/list_reader
[3, 17,42]
    3 numbers: 3 17 42
 [ ] 
    0 numbers:
[3, 17
    expected ']' at position 6
[3, ]
    expected a number at position 4
[3 17]
    expected ']' at position 3
[3] 17
    extra text after the list at position 4
3
    expected '[' at position 0
```

The last check, "extra text after the list", is easy to forget. Without it, `[3] rm everything` would count as a valid list.

> **Common mistake:** Searching the text for `"on":true` with `find`. It fails on `"on" : true`, which is the same JSON. It succeeds on `{"note":"\"on\":true"}`, which is not.

## The shape of an API

You have a language and a format. What should the addresses look like? A widely used style is called REST. Its core idea: the target names a **thing**, and the method says what to do with it.

| Style | Switch on the red LED | Read it |
|---|---|---|
| verbs in the address | `GET /switchLed?led=red&on=1` | `GET /getLed?led=red` |
| REST | `PUT /api/leds/red` with `{"on":true}` | `GET /api/leds/red` |

> **Key term — REST:** a style of web API in which each target names a resource, and `GET`, `PUT`, `POST` and `DELETE` have their usual meaning.

The first version has a real problem, and it is not the look. `GET` promises to change nothing. Browsers fetch pages ahead of time, and search programs follow every link. If a `GET` switches an LED, then some program that only wanted to look will switch it. With `PUT`, the body states what the LED should **be**, so repeating it does no harm.

The answer should help the caller as well: the right status code, and on failure a body such as `{"error":"no led called blue"}`.

> **Pi 4B limit:** The TMP102 measures only about four times a second, and asking it occupies the slow I2C bus. If every `GET` read the sensor, a hundred requests would queue up behind one wire, and with them everybody on the loop. Our servers measure once a second on a timer and give every visitor the latest value.

> **On the bench:** Give the Pi's processor temperature a label. `printf '{"cpu":%s}\n' "$(cat /sys/class/thermal/thermal_zone0/temp)" | python3 -m json.tool` checks the JSON and prints it nicely. Then leave out a quotation mark and see how `json.tool` complains.

## Check yourself

1. A device name contains a line feed. How does it appear in the JSON text?

<details><summary>Answer</summary>As the two characters <code>\n</code>, a backslash and the letter. A real line feed inside a string is not allowed.</details>

2. In `list()`, why is the comma read with `accept` and the closing bracket with `expect`?

<details><summary>Answer</summary>After a number there is a choice: a comma or the end. If there is no comma, only the bracket is left, and anything else is an error.</details>

3. Your API has `POST /api/leds/red/toggle`. A phone's answer gets lost and it tries again. What is wrong, and what would be better?

<details><summary>Answer</summary>The LED is switched twice. Let the client say which state it wants: <code>PUT /api/leds/red</code> with <code>{"on":true}</code>.</details>

## Recap

- Escape every text that you put into JSON, and write numbers with `std::to_chars`.
- Read with one position and four small functions, and check that nothing is left at the end.
- Targets name things, methods act on them, and `GET` never changes anything.

You have all the pieces. In the tutorial, you put a page and an LED API on your event loop and open it on your phone.
