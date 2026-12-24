# Requests that lie

**Where we are.** You can now follow a message through any number of pieces. Module 09 taught you to distrust a length field, and SNP had only one. HTTP carries its length as text, among any number of other headers, and everyone on the network can send you some. This lesson goes through the lies one by one, and then through one that your own server might tell.

## The bouncer's list

Picture a bouncer with a short list of rules. The bouncer does not try to guess what a strange guest might have meant. Whoever is not clearly fine stays outside. A parser should work like that. In the past many of them were helpful instead, and repaired what they did not understand. Two helpful programs then repaired the same message in two different ways, and that turned out to be a hole.

## Lie 1: a length that is not a number

`Content-Length` must be digits and nothing else. C++ has several functions that turn text into a number, and some of them are far too friendly. `demos/length_check.cpp` compares two:

```cpp
// What two standard functions make of a hostile Content-Length.
#include <charconv>
#include <cstddef>
#include <iomanip>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

constexpr std::size_t max_body = 1024 * 1024;

std::string trusting(const std::string& text) {
  try {
    return std::to_string(std::stoul(text));
  } catch (const std::exception&) {
    return "refused";
  }
}

// Digits from the first character to the last, and a value that fits.
std::optional<std::size_t> strict(std::string_view text) {
  std::size_t value = 0;
  const char* const end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, value);
  if (result.ec != std::errc{} || result.ptr != end) return std::nullopt;
  return value;
}

int main() {
  std::cout << std::left << std::setw(28) << "Content-Length" << std::setw(22) << "std::stoul"
            << "our check\n";
  for (const std::string text : {"18", "0", "-1", "+5", " 5", "5x", "5, 5", "",
                                 "99999999999999999999999", "2000000"}) {
    const auto size = strict(text);
    std::string verdict = "refused";
    if (size) verdict = *size > max_body ? "too long" : std::to_string(*size);
    std::cout << std::setw(28) << '"' + text + '"' << std::setw(22) << trusting(text) << verdict << "\n";
  }
}
```

- `strict` uses `std::from_chars` and checks two things. `result.ec` is an error if there are no digits or if the value does not fit. `result.ptr` shows where the function stopped, and that must be the very end.
- `from_chars` takes a base as an optional last argument, as in module 06. Base 16 reads the sizes of chunks from lesson 2.

```text
$ ./build/m15/length_check
Content-Length              std::stoul            our check
"18"                        18                    18
"0"                         0                     0
"-1"                        18446744073709551615  refused
"+5"                        5                     refused
" 5"                        5                     refused
"5x"                        5                     refused
"5, 5"                      5                     refused
""                          refused               refused
"99999999999999999999999"   refused               refused
"2000000"                   2000000               too long
```

`std::stoul` turns `-1` into the largest number there is, without any complaint. A server that reserves that much memory is finished.

## Lie 2: a length that is too large

`2000000` is a proper number. You still don't want it. The lab's parser has two limits:

| What | Limit | Why this much |
|---|---|---|
| start line and headers together | 16 KiB | browsers stay far below it |
| body | 1 MiB | plenty for commands and readings |

The body limit is checked as soon as the length is known, before a single body byte arrives. The limit for headers has to be checked while there is **no line end in sight**, because a hostile client will never send one. You saw the same rule in `LineDecoder`. It also has to count all lines together, or else 100,000 short headers would slip through.

> **Pi 4B limit:** Limits come from arithmetic, not from taste. 32 visitors, each with a body of 1 MiB, can occupy 32 MiB. On a Pi with 2 GB that is harmless. Without the body limit, one visitor alone could take everything, and Linux would start to stop programs in order to save itself.

There is a trap in the comparison itself. Say `have` bytes are here and `more` are announced:

```cpp
if (have + more > max) …       // wrong: the sum can wrap round to a small number
if (more > max - have) …       // right: have never exceeds max, so this cannot wrap
```

With chunks this is a real attack. Send 5 bytes, then announce a chunk of `FFFFFFFFFFFFFFFE` bytes. The sum is 3.

## Lie 3: two different lengths

What if a request has `Content-Length: 5` and also `Content-Length: 50`? Or a length and `Transfer-Encoding: chunked`? In larger set-ups there is another server in front of yours, called a **proxy**, which passes requests on. If the proxy believes the first length and your server the second, they disagree about where the request ends:

```text
 the proxy sees:   [ request 1 .................. ][ request 2 ]
 the server sees:  [ request 1 ][ hidden request ][ request 2 ]
```

> **Key term — request smuggling:** hiding a second request inside the first, by describing its length or its line ends in a way that two programs read differently.

The defence is to refuse everything ambiguous:

- two different `Content-Length` or `Host` headers: refused;
- `Transfer-Encoding` in a request: refused, because our clients never need it;
- a line that ends with `\n` alone, or has a `\r` in the middle: refused;
- a space before the colon, as in `Host : pi`: refused.

Other headers may be repeated. The standard says that this is the same as one header with a list, so `A: 1` and `A: 2` become `A: 1, 2`.

## Storing headers

`Content-Length` and `content-length` must land in the same place, or the check for two lengths is easily fooled. A `std::map` keeps its keys in order, and for that it only ever asks one question: does `a` come before `b`? If neither comes before the other, the map takes them for the same key. You may supply the question yourself, as a third type. It is a struct with an `operator()`, which means that its objects can be called like a function:

```cpp
struct ShorterFirst {
  bool operator()(const std::string& a, const std::string& b) const { return a.size() < b.size(); }
};
std::map<std::string, int, ShorterFirst> by_length;   // "red" and "off" are the same key here
```

The lab's type `Headers` is such a map. Its question, `IgnoreCaseLess`, is given. It compares the names letter by letter, each turned into lower case first. So `headers.find("content-length")` finds the header in any spelling.

A value may have spaces and tabs around it that do not count. Two functions of `std::string` find where the real text begins and ends:

| Call, with `text` = `"  on "` | Result |
|---|---|
| `text.find_first_not_of(" \t")` | 2, the first character that is neither a space nor a tab |
| `text.find_last_not_of(" \t")` | 3, the last one |

From the first to the last are `last - first + 1` characters. If there is nothing but space, both return `std::string::npos`. `find_first_not_of` also takes a start position, like `find`.

One function of `std::map` does "store it if it is new" in a single step:

```cpp
const auto [it, is_new] = headers.emplace(name, value);
```

`is_new` says whether the entry was added. If it was not, nothing changed, and `it->second` is the value that was there before. You can compare it, or change it in place: `it->second += ", 2"` changes the text inside the map. The `const` does not forbid that. It only stops you from making `it` point to another entry.

## Lie 4: the one your own server tells

Now the other direction. Suppose the device has a name that its owner can choose, and your server puts it into a header. Text from outside goes into a place where line ends have a meaning. `demos/smuggled_line.cpp`:

```cpp
// What happens when text from outside is copied into a header.
#include <iostream>
#include <string>
#include <string_view>

std::string answer(const std::string& device_name) {
  return "HTTP/1.1 200 OK\r\nX-Device: " + device_name + "\r\nContent-Length: 2\r\n\r\nok";
}

// A header value may hold any printable character, and a tab. A line end is not printable.
bool is_safe_value(std::string_view text) {
  for (const char c : text) {
    const auto byte = static_cast<unsigned char>(c);
    if ((byte < 0x20 && c != '\t') || byte == 0x7F) return false;
  }
  return true;
}

int main() {
  const std::string honest = "kitchen";
  const std::string hostile = "x\r\nContent-Length: 0\r\nSet-Cookie: user=admin";
  std::cout << answer(honest) << "\n\n" << answer(hostile) << "\n\n";
  std::cout << "honest name safe?  " << std::boolalpha << is_safe_value(honest) << "\n"
            << "hostile name safe? " << is_safe_value(hostile) << "\n";
}
```

```text
$ ./build/m15/smuggled_line
HTTP/1.1 200 OK
X-Device: kitchen
Content-Length: 2

ok

HTTP/1.1 200 OK
X-Device: x
Content-Length: 0
Set-Cookie: user=admin
Content-Length: 2

ok

honest name safe?  true
hostile name safe? false
```

The second name contained line ends, and so it could add headers of its own. The browser believes that your server sent them. This is **header injection**. The cure is a check on the way out: a value with control characters is refused, and so is a name with anything but letters, digits and a few symbols. The lab's `serialize` throws `std::invalid_argument` for it. It does not throw `ParseError`, because this time the mistake is in our own program.

> **Common mistake:** Comparing a plain `char` with `0x20`. On the Pi `char` is unsigned, on a PC it is signed. There the bytes of `é` are negative and count as "smaller than a space". Convert to `unsigned char` first, as in `is_safe_value`. You met this in module 04.

## What to do with a liar

After a `ParseError` the parser does not know where the next request would begin. So answer `400 Bad Request` and close the connection. Do not search for the next `GET`. A body may contain that word.

> **On the bench:** Send lies to `one_page`, which checks nothing: `printf 'GET / HTTP/1.1\r\nHost : x\r\nContent-Length: -1\r\n\r\n' | nc -N 127.0.0.1 8080`. It answers 200. At the end of the lab, send the same line to your own server and compare.

## Check yourself

1. A request has `Content-Length: 5, 5`. The two numbers agree. Why does our parser refuse it anyway?

<details><summary>Answer</summary>Only digits are a length. As soon as you accept a second spelling, another program in the chain may read it differently, and nobody honest sends it.</details>

2. A client sends 20 KB without any line end. When should the parser give up?

<details><summary>Answer</summary>As soon as more than 16 KiB are waiting. If it checked the length only after finding a line end, it would collect for ever.</details>

3. Why does `serialize` throw `std::invalid_argument` and the parser `ParseError`?

<details><summary>Answer</summary>The parser reports bad input from outside, which is normal and leads to a 400. A line end in a header that we are about to send is a bug in our own program.</details>

## Recap

- Only digits are a length. Check it against a limit before the bytes arrive, in a way that cannot overflow.
- Refuse whatever two programs could read in two ways.
- Text from outside is dangerous on the way out, too.

You now know how to carry a body safely. The last lesson is about what to put into it, and the same danger waits there with quotation marks.
