# A library in one header

**Where we are.** `trim` lives in lesson 6's program and `parse_number` in lesson 7's. From today you collect such pieces in one place. In the lab you start **netkit**, your own library, which grows with every module and ends up inside the finished device. This lesson shows how a library of this kind is laid out, and what each of its odd-looking lines prevents.

## Include means paste

The compiler replaces an `#include` line with the content of the file. That is all it does. So the simplest library is a file with complete functions in it: a **header-only** library. Nothing has to be built or installed first. The price is that every program compiles the code again. For small headers that is a fair price, even on a Pi.

Because it is a paste, three things can go wrong, and there is one rule against each:

| Rule | Without it |
|---|---|
| `#pragma once` at the top | a header that is included twice defines everything twice |
| `inline` before each function | two `.cpp` files that include it each contain the function, and the program can't be put together |
| everything inside a `namespace` | your `trim` collides with somebody else's `trim` |

> **Key term — namespace:** a region for names. Inside `namespace numbers { … }` a function `trim` has the full name `numbers::trim`. You have used one from the first day: `std`.

## See it in C++

The library is `demos/numbers.hpp`:

```cpp
// A small header-only library: from text to numbers.
#pragma once
#include <charconv>
#include <cstdint>
#include <optional>
#include <string_view>

namespace numbers {

// The text without the spaces and line ends around it. A view into the caller's text.
inline std::string_view trim(std::string_view text) {
  while (!text.empty() && (text.front() == ' ' || text.front() == '\n')) text.remove_prefix(1);
  while (!text.empty() && (text.back() == ' ' || text.back() == '\n')) text.remove_suffix(1);
  return text;
}

// The whole text must be one number that fits into 32 bits. Otherwise: nothing.
inline std::optional<std::int32_t> parse(std::string_view text) {
  std::int32_t value = 0;
  const char* end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, value);
  if (result.ec != std::errc{} || result.ptr != end) return std::nullopt;
  return value;
}

}  // namespace numbers
```

The functions are those of lessons 6 and 7. `parse_number` could become `parse`, because its full name `numbers::parse` still says what it does. A program that uses the library, `demos/total.cpp`:

```cpp
// Adds up its arguments, with the library in numbers.hpp.
//   total NUMBER...
#include <iostream>

#include "numbers.hpp"

int main(int argc, char** argv) {
  std::int64_t sum = 0;  // 64 bits: many 32-bit numbers fit into it
  for (int i = 1; i < argc; ++i) {
    const auto number = numbers::parse(numbers::trim(argv[i]));
    if (number) {
      sum += *number;
    } else {
      std::cerr << "total: skipped '" << argv[i] << "'\n";
    }
  }
  std::cout << sum << "\n";
  return 0;
}
```

- `"numbers.hpp"` in quotation marks: the compiler looks first in the folder of the file that says `#include`. Angle brackets, as in `<iostream>`, skip that folder.
- `auto` takes the type from the right side, here `std::optional<std::int32_t>`.
- The header includes everything that it needs itself. So a program can include it first or last, and it works either way.

## Run it

```text
$ ./build/m02/total 5 7 x " 8 " 2147483647 2147483647
total: skipped 'x'
4294967314
```

`" 8 "` was trimmed. The sum is far beyond 32 bits, and fits.

That holds for the sum only. **Each argument must still fit into 32 bits**, because `parse` returns an `std::int32_t` or nothing. `total 5 3000000000` skips the second argument and prints 5.

## Take `inline` away

One of the three rules only shows its worth in a program with **two** source files. Try it in `~/bench`:

```text
pi@sentinel:~/course/code $ mkdir -p ~/bench
pi@sentinel:~/course/code $ cp m02-systems-cpp/demos/numbers.hpp ~/bench
pi@sentinel:~/course/code $ cp m02-systems-cpp/demos/total.cpp ~/bench
pi@sentinel:~/course/code $ cd ~/bench
pi@sentinel:~/bench $ nano second.cpp
```

`second.cpp` is short:

```cpp
#include "numbers.hpp"
bool is_number(const char* text) { return numbers::parse(text).has_value(); }
```

Now delete the two words `inline` in `~/bench/numbers.hpp`, and build one program from both files:

```text
$ g++ -std=c++20 total.cpp second.cpp -o two
… second.cpp:(.text+0x0): multiple definition of `numbers::trim(…)';
  … total.cpp:(.text+0x0): first defined here
…
collect2: error: ld returned 1 exit status
```

(Shortened; a second message of the same kind is about `parse`.) `g++` translates each `.cpp` file on its own, and both have pasted the header. Then the **linker** `ld` puts the parts together, finds two functions with the same name, and gives up.

`inline` in front of a function says: "this may turn up in several parts; they are all the same one, keep one". Put the two words back, run the line again, and it is silent.

`#pragma once` doesn't help here. It stops a second paste into the **same** `.cpp` file, and these are two. Functions that are written inside a class count as `inline` without the word. That is why `FdGuard` had none.

When you are finished, go back with `cd ~/course/code`.

## Where the compiler looks

netkit's headers stand in a folder `nk`, and a program writes `#include "nk/unique_fd.hpp"`. The compiler has to be told where that folder is. The flag `-I` adds a place to search: `g++ -I path/to/include …`. The course's build does it for you, with two places in this order:

1. the `include` folder of the lab that is being built, such as `m02-systems-cpp/lab/starter/include`
2. `netkit/include`, which holds the finished copies of all headers

The first match wins. So a lab always tests **your** version of the header it is about, and takes everything else from the finished library. The labs of later modules don't contain this module's headers. So they use the finished `unique_fd.hpp`, whatever state yours is in.

> **Common mistake:** Writing `using namespace std;` in a header. `using` makes names available without their prefix, which is comfortable in a `.cpp` file. But a header is pasted, so you would force it on everyone who includes it.

> **Coming from C#:** A C++ namespace looks the same, but it has nothing to do with files or projects. The compiler finds a function only if you have included the file it is in. The namespace alone tells it nothing about where to look.

> **Pi 4B limit:** Header-only code is compiled again in every program, and the Pi's compiler is not fast. That is one reason why the headers of this course are short, and why `-j2` builds two programs at a time.

> **On the bench:** Measure the price: `time g++ -std=c++20 m02-systems-cpp/demos/total.cpp -o ~/bench/total_timed`. `real` is what you waited. Almost all of it goes into `<iostream>` and the other standard headers, not into your two functions.

## Check yourself

1. You add `int answer() { return 42; }` to a header. A program with one source file works. A program with two source files that both include it doesn't. What is missing?

<details><summary>Answer</summary><code>inline</code> before the function. Each source file contains its own <code>answer</code>, and the linker refuses to choose.</details>

2. The lab of this module contains `error.hpp`, and `netkit/include/nk` contains a finished `error.hpp` as well. Which one do your tests use?

<details><summary>Answer</summary>Yours. The lab's include folder is searched first, and the first match wins. In module 03 it is the other way round: that lab has no <code>error.hpp</code> of its own, so it gets the finished one.</details>

3. Why may `numbers.hpp` return a `string_view` from `trim`, after everything lesson 6 said?

<details><summary>Answer</summary>It is a view into the caller's own text. The comment says so, and it is the caller's job to keep that text alive.</details>

## Recap

- `#include` pastes a file. A header-only library is a file with complete functions.
- `#pragma once` is against two pastes into one file, `inline` against the same function in two files, a `namespace` against equal names.
- `-I` adds a folder to search, and the first match wins.

Your library can offer functions to a program. The next step turns this round: a program hands a function to the library.
