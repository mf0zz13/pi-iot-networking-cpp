# Borrowing: looking without owning

**Where we are.** Since lesson 5, ownership can travel, and every file has exactly one owner. Now look at the other side. `read` fills a buffer, a parser looks at a text. They need access for the length of one call, and own nothing. This lesson makes that visible in the function's signature, and shows how borrowing goes wrong.

## Reading a library book

You read a library book without buying it. Two rules apply. You don't throw it away when you are finished, and you can't go on reading once it is no longer there. In C++ the same two rules hold: never release what you have borrowed, and use it only while it is still there, in the same place.

For descriptors, the parameter type says which it is. `UniqueFd` is the owner that you will write in this module's lab:

| Signature | Reads as |
|---|---|
| `void log_to(int fd)` | I borrow the descriptor. You still close it. |
| `void log_to(UniqueFd fd)` | I take it over. You must move it in. |
| `UniqueFd open_log()` | I give it to you. Now you are the owner. |

So in an ordinary function, a plain `int fd` parameter means "borrowed". There is one exception, and you have met it: an **owner** takes a number over. After `FdGuard guard(fd);` the guard closes `fd`, and you must not. In the lab's `UniqueFd` there are two such places, the constructor and `reset(fd)`.

At the call you can see which it is. `get()` shows the number, and `release()` gives it away:

| Call | Who closes the descriptor? |
|---|---|
| `read_text(owner.get())` | still `owner`: `read_text` only borrows |
| `other.reset(owner.release())` | now `other`, and `owner` is empty |

## A view: an address and a length

In module 01 you passed a pointer and a size, as in `write_all(fd, data, size)`. Nothing kept the two together. Pass a wrong size, and the compiler stays silent. C++ has two small types that hold both:

> **Key term — std::span:** an address and a number of elements, from `<span>`. It looks at elements that somebody else owns. `std::span<const T>` promises to look and not to write.

> **Key term — std::string_view:** the same idea for text that you only read, from `<string_view>`.

```text
 std::array<char, 64> buffer             the owner
 +---+---+---+---+---+----+---+---+-- - -
 | 4 | 8 | 2 | 1 | 2 | \n | 0 | 0 |
 +---+---+---+---+---+----+---+---+-- - -
   ^                    ^
   |<--- 6 elements --->|
   span: [address, 6]                    a view
```

One function with a `span` parameter accepts a `std::array`, a `std::vector`, or a part of either. `span.first(n)` gives the first `n` elements as a new view, without copying anything. A `string_view` accepts a `std::string` or a text in quotes. It can be made smaller at both ends, with `remove_prefix(1)` and `remove_suffix(1)`. The text itself stays as it is.

`std::array<T, N>` is a built-in array that behaves like a proper object: it knows its `size()`, and it can be copied.

## See it in C++

`demos/borrow.cpp` reads a short text and shows it without the spaces around it:

```cpp
// Functions that look at somebody else's memory without owning it or copying it.
//   borrow < FILE     shows the text in FILE without the spaces around it
#include <unistd.h>
#include <array>
#include <cerrno>
#include <iostream>
#include <span>
#include <string_view>
#include <system_error>

// Fills `into` from fd. Borrows both: it closes nothing and frees nothing.
std::size_t read_some(int fd, std::span<char> into) {
  const ssize_t got = read(fd, into.data(), into.size());
  if (got < 0) throw std::system_error(errno, std::generic_category(), "read");
  return static_cast<std::size_t>(got);
}

// Accepts an array, a vector or a part of either. const: it may look but not write.
int count_newlines(std::span<const char> characters) {
  int count = 0;
  for (const char c : characters) {
    if (c == '\n') ++count;
  }
  return count;
}

// Moves the two ends of the view inwards. No character is copied or changed.
std::string_view trim(std::string_view text) {
  while (!text.empty() && (text.front() == ' ' || text.front() == '\n')) text.remove_prefix(1);
  while (!text.empty() && (text.back() == ' ' || text.back() == '\n')) text.remove_suffix(1);
  return text;
}

int main() {
  try {
    std::array<char, 64> buffer{};                 // main owns these 64 characters
    const std::size_t got = read_some(0, buffer);  // descriptor 0 belongs to whoever started us
    const std::span<const char> filled = std::span(buffer).first(got);  // the real part
    std::cout << got << " bytes, " << count_newlines(filled) << " newline(s)\n";

    const std::string_view text(filled.data(), filled.size());
    const std::string_view trimmed = trim(text);
    std::cout << "text:    " << text.size() << " characters\n";
    std::cout << "trimmed: " << trimmed.size() << " characters: '" << trimmed << "'\n";
  } catch (const std::system_error& e) {
    std::cerr << "borrow: " << e.what() << "\n";
    return 1;
  }
  return 0;
}
```

- `read_some(0, buffer)` passes an array where a span is expected. The span is made on the spot, with the right size. You can't pass a wrong one any more.
- Nobody closes descriptor 0. We did not open it, so it is borrowed.
- `.first(got)` is module 01's rule about short reads, written as a view: only the first `got` characters are real.
- `trim` returns a view into the text that it was given. That is fine as long as `buffer` lives, and it lives until the end of the `try` block.

## Run it

```text
$ printf '  48 212 \n' | ./build/m02/borrow
10 bytes, 1 newline(s)
text:    10 characters
trimmed: 6 characters: '48 212'
$ ./build/m02/borrow < /sys/class/thermal/thermal_zone0/temp
6 bytes, 1 newline(s)
text:    6 characters
trimmed: 5 characters: '36511'
```

`text` still has all its characters after the trimming. Only the view became smaller, and the space in the middle is untouched.

> **Common mistake:** Passing `view.data()` to a function that expects a C string, such as `open`. A C string ends at a `'\0'`, and a view may stop in the middle of a longer text, where there is none. For a path, use a `std::string` and `.c_str()`.

## When the owner goes first

A view doesn't keep its text alive. `demos/dangling_view.cpp` gets this wrong on purpose:

```cpp
// A view that outlives its text. This program has a real memory bug: run it under Valgrind.
#include <iostream>
#include <string>
#include <string_view>

std::string_view log_name(int day) {
  const std::string name = "/var/tmp/temperature-log-" + std::to_string(day) + ".csv";
  return name;  // the string ends here; the view still points at its characters
}

int main() {
  std::cout << log_name(7) << "\n";
  return 0;
}
```

The view that `return` makes holds the same address as `name` and the length 30. No character is copied. Then `name` ends at the closing brace of `log_name`, and its destructor gives the characters back to the heap. The heap can use that memory again at once, and here it writes some notes of its own over the beginning. The view doesn't change. It still holds the old address. It **dangles**.

```visual
file: dangling-view.html
caption: Compare the view before and after step 3. Then compare the block.
text: On the left is what the program holds: the string name in log_name(7), the view in main, and what main prints. On the right is one block in the heap, at the address 0x4de3080. There are four steps.
  Step 1: name is made. Its block holds the 30 characters /var/tmp/temperature-log-7.csv. name itself holds the address 0x4de3080 and the length 30, and it is the owner.
  Step 2: return name makes a view. main now holds the same address and the same length. No character is copied.
  Step 3: the closing brace. name ends and gives the block back. The heap writes over the first 16 characters, and the last 14, ture-log-7.csv, are still there. The view has the same address and the same length as before. Now it dangles.
  Step 4: main reads at the old address. It prints 16 characters of rubbish, shown as question marks, and then ture-log-7.csv. Nothing in the view could have warned it.
  The picture is a simulation. The address comes from the Valgrind report below, and the rubbish from a run without Valgrind.
```

The compiler builds this without a warning. When we ran it, the first 16 characters were rubbish and the rest was right: `ture-log-7.csv` stood at the end. Yours may look different, or even correct. Valgrind shows what really happened. Shortened, with `…` for what is left out:

```text
$ valgrind -q ./build/m02/dangling_view
==2161305== Invalid read of size 8
…
==2161305==    by 0x10A04F: main (dangling_view.cpp:12)
==2161305==  Address 0x4de3080 is 0 bytes inside a block of
             size 31 free'd
…
==2161305==    by 0x109FEB: log_name(int) (dangling_view.cpp:9)
…
```

Read it as in module 01. An invalid read, in line 12 of your file. "Inside a block … free'd" is new: this memory was yours once and has been given back. Its size is 31, the 30 characters and the `'\0'` that a `std::string` keeps behind them. The second list says where: line 9, the closing brace of `log_name`. The destructor did its work, and the view was still in use.

The repair is to return a `std::string`: give, don't lend. A good habit: use views as **parameters**, and think twice before you return one or store one in a class.

**Valgrind does not find every dangling view.** It found this one because the name is long, and its characters were on the heap. On the Pi, a `std::string` keeps up to 15 characters inside the string object itself. We tried a short text, `std::string_view t = trim(std::string("  hot  "));`, and printed `t` on the next line. That view dangles as well, and Valgrind said nothing. As in module 01: a report is proof of a mistake, and silence is no proof that there is none.

## When the owner moves its data

The owner can also be alive, and the view dangles all the same:

```cpp
std::vector<char> log(4, 'x');
std::span<const char> view = log;
log.push_back('y');               // no room left: log moves to a larger block
std::cout << view[0] << "\n";     // view still points into the old one
```

A vector that grows may need a larger block. It moves its elements there and gives the old block back. Valgrind reported `Invalid read of size 1` for the last line. A `std::string` does the same when you append to it. So take a view when you need it, and take it again after anything that can change the owner's size.

> **Coming from C#:** In C# a reference keeps its object alive, so this can't happen there. In C++, a reference, a span and a string_view are all a promise made by **you** that the owner lives longer and leaves its data where it is.

> **Pi 4B limit:** Views save work as well as memory. Copying a text of more than 15 characters normally means a trip to the heap, and a device that parses messages all day makes many. A `string_view` is 16 bytes on the Pi, however long the text is.

> **On the bench:** The second run above used the sensor inside your Pi's processor. Run it a few times. The number changes, and the size stays at 6 bytes: five digits and a newline.

## Check yourself

1. A function is declared `void save(int fd, std::string_view line)`. After the call, who closes `fd`, and who owns the text?

<details><summary>Answer</summary>The caller, both times. <code>save</code> is an ordinary function and no owner, so its <code>int fd</code> is borrowed. A view always is.</details>

2. `trim` returns a view and is right. `log_name` returns a view and is wrong. What is the difference?

<details><summary>Answer</summary><code>trim</code> returns a part of the caller's text, which lives on after the call. <code>log_name</code> returns a view of its own local string, which ends with the function.</details>

3. `std::string_view t = trim(std::string("  hot  "));` and then `std::cout << t;` on the next line. Is that safe?

<details><summary>Answer</summary>No. The string has no name, so it ends at the end of the first line, and <code>t</code> dangles, even if Valgrind is silent about such a short text. Written as one statement, <code>std::cout &lt;&lt; trim(std::string("  hot  "));</code>, it is safe: an unnamed object lives until the whole statement is finished.</details>

## Recap

- In an ordinary function, `int fd` means borrowed. Only an owner's constructor and `reset` take a number over.
- `std::span` and `std::string_view` are an address and a length. They own nothing.
- What a view points at must stay alive and stay in place. Valgrind finds many dangling views, but not all.

`trim` can always answer. A function that turns a text into a number can't, because the text may be `oops`. What should it return then?
