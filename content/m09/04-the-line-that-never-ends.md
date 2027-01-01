# The line that never ends

**Where we are.** Your decoder keeps what is unfinished, and waits for the rest (lesson 2). It accepts both kinds of line ending (lesson 3). It is patient, and patience is what this lesson is about. A sender who never ends his line can take the whole memory of your Pi, without breaking a single rule that you have written down.

## The visitor who doesn't come to the point

Somebody calls the office and begins a sentence. You write it down. The sentence goes on. You take a second sheet, then a third. You can't say "that is wrong", because the sentence may still turn out fine. After an hour your desk is full, and nobody else can use it.

The decoder is in the same position. As long as no `\n` comes, everything on the table is one unfinished line, and the next byte might be the end. So it waits, and the table grows.

The sender needn't be evil for that. Somebody opens your port with a program that speaks something else entirely, or copies a picture into the wrong connection.

> **Key term — limit:** the largest size that a program accepts from outside. A limit belongs to every message whose end somebody else decides.

Sooner or later you have to say "that is long enough". The question is when you say it.

## Too late, or in time

There are two places where you can compare the length with the limit:

```text
 a line is finished? -- yes --> too long? --> refuse
        |
        no  --> wait                 (A) judges at the end

 too long so far?     -- yes --> refuse
        |
        no  --> finished?  -- no --> wait
                                     (B) judges at once
```

(A) comes to mind first: "a line may have at most 4096 bytes", so you look at a line and count. But a line that never ends is never looked at. The check is there, it is right, and it never runs.

In (B) you also count what is **unfinished**. If the beginning is too long already, no byte in the world can make the line shorter.

## See it in C++

`demos/endless_line.cpp` sends 32 MiB of the letter `a` to both decoders. They have the same limit of 4096, and they differ in one condition:

```cpp
// A sender that never ends its line, and two decoders with the same limit of 4096.
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

#include "memory.hpp"
#include "nk/bytes.hpp"

// Knows only \n. Here a \r would count as text, so this is not yet the decoder of the lab.
class LineTable {
 public:
  LineTable(std::size_t max_line, bool judges_unfinished_lines)
      : max_line_(max_line), judges_unfinished_lines_(judges_unfinished_lines) {}

  void feed(std::string_view piece) { table_ += piece; }

  std::optional<std::string> next() {
    const std::size_t newline = table_.find('\n');
    const bool finished = newline != std::string::npos;
    // Without a newline, everything on the table belongs to one unfinished line.
    const std::size_t length = finished ? newline : table_.size();
    if ((finished || judges_unfinished_lines_) && length > max_line_) {
      throw nk::ParseError("line too long");
    }
    if (!finished) return std::nullopt;
    const std::string line = table_.substr(0, newline);
    table_.erase(0, newline + 1);
    return line;
  }

 private:
  std::string table_;
  std::size_t max_line_;
  bool judges_unfinished_lines_;
};

void listen_to_the_endless_line(LineTable table) {
  const std::string piece(64 * 1024, 'a');   // 64 KiB, and no newline in it
  const long before = memory_in_use();
  std::size_t arrived = 0;
  try {
    for (int number = 1; number <= 512; ++number) {
      table.feed(piece);
      arrived += piece.size();
      while (table.next()) {
      }
      if (number % 128 == 0) {
        std::cout << "  " << arrived / 1024 / 1024 << " MiB have arrived, no line yet. Memory grew by "
                  << (memory_in_use() - before) / 1024 << " MiB" << std::endl;
      }
    }
    std::cout << "  now a newline" << std::endl;
    table.feed("\n");
    table.next();
  } catch (const nk::ParseError& problem) {
    std::cout << "  refused after " << arrived / 1024 << " KiB: " << problem.what() << std::endl;
  }
}

int main() {
  std::cout << "judges a line when it is finished\n";
  listen_to_the_endless_line(LineTable(4096, false));
  std::cout << "judges unfinished lines, too\n";
  listen_to_the_endless_line(LineTable(4096, true));
}
```

- `LineTable` is simplified: it knows only `\n`. A `\r` counts as text here. What has to change for `\r\n` comes below, and in the lab you build it.
- `length` is the length of the finished line, or of everything that waits.
- `(finished || judges_unfinished_lines_)` is the difference between (A) and (B).
- `ParseError` is yours, from module 04. It means "what came from outside is not what it should be".
- `memory_in_use()` is in `demos/memory.hpp`. It reads the line `VmRSS` in `/proc/self/status`. There the kernel tells every program how much memory it really uses.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m09/endless_line
judges a line when it is finished
  8 MiB have arrived, no line yet. Memory grew by 8 MiB
  16 MiB have arrived, no line yet. Memory grew by 16 MiB
  24 MiB have arrived, no line yet. Memory grew by 24 MiB
  32 MiB have arrived, no line yet. Memory grew by 32 MiB
  now a newline
  refused after 32768 KiB: line too long
judges unfinished lines, too
  refused after 64 KiB: line too long
```

The first decoder has a limit of 4096 bytes, and stores 32 MiB. Only when the newline came at last did it look, and refuse. We stopped at 32 MiB, because the demo shouldn't bring your Pi down. A stranger has no such reason.

The second one refused after the first piece. It never held more than its limit and one receive.

## What counts, and what doesn't

The limit is about the text, and not about its end mark. Otherwise a line of exactly 4096 bytes would be allowed on Linux and refused from Windows, although both have written the same.

The limit counts bytes, and not letters, because bytes are what fills the memory. With `é`, one letter has two of them (module 04, lesson 9).

For unfinished lines there is a catch, and you know it from lesson 3: a `\r` at the end may be the first half of an end mark. With a limit of 6:

| On the table | Text so far | Verdict |
|---|---|---|
| `red on` | 6 bytes | wait |
| `red on\r` | 6, the `\r` may be half an end | wait |
| `red on\r\n` | 6 | hand out `red on` |
| `red on\rx` | 8, it was text after all | refuse |

So the order in the decoder is: find the `\n`. Take the text in front of it, or everything if there is none. Take away one `\r` at the end. **Then** compare with the limit. And only then ask whether the line is finished.

> **Common mistake:** Comparing first and taking the `\r` away afterwards. Every test that you type on Linux passes. A line of the full length from Windows is refused, and you get a report that says "sometimes it doesn't work".

## Which number?

Far above what an honest sender needs, and far below what hurts you. The longest command of your LED server has 14 bytes, `led yellow off`, if there is one space between the words. The `read_line` of module 08 allowed 128, and it counted a `\r` as one of them. The new rule doesn't. The `LineDecoder` of the lab allows 4096 if you say nothing, because later modules use it for longer lines, and because 4096 bytes hurt nobody.

> **Pi 4B limit:** Your Pi has between 1 and 8 GB of memory, and everything that runs on it shares them. When they are used up, Linux ends some program to save the rest. It usually takes the largest one, and that is yours. It can't switch its LEDs off any more. One may stay on, depending on the version of the kernel (module 03), so a lit LED doesn't prove that the program still runs. And nobody is there to start it again. A stranger who never finishes a line must cost you kilobytes.

> **On the bench:** While the demo runs, look at it from a second SSH window with `top`, and watch the column `RES`. It shows the same number as `VmRSS`.

## Check yourself

1. The limit is checked only when the `\n` has been found. What can a sender do?

<details><summary>Answer</summary>Send bytes for ever, without a <code>\n</code>. The check never runs, and the table grows until the memory is full.</details>

2. The limit is 4. The decoder gets `abcd\r` and then `\n`. What does it say after each piece?

<details><summary>Answer</summary>First "I need more": the <code>\r</code> may be half an end mark, so there are 4 bytes of text. Then it hands out <code>abcd</code>. (The simplified <code>LineTable</code> would refuse the first piece, because it counts the <code>\r</code>.)</details>

3. Isn't a time limit from module 08 enough? Whoever sends nothing for 30 seconds is dropped.

<details><summary>Answer</summary>No. This sender isn't silent, he talks without a break. The time limit is against silence, and the length limit is against talking.</details>

## Recap

- What is unfinished needs a limit, too. Otherwise somebody else decides how much memory you use.
- Judge the unfinished line at once. At its end it may be too late.
- The end mark doesn't count, and a `\r` at the end may be half of one.

With that your decoder for lines is complete, and you will write it in the lab. It has one weakness that no limit repairs. It shows when the room is at ten degrees.
