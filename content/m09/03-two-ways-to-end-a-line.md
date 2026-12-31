# Two ways to end a line

**Where we are.** You have a decoder for records with a `;` at the end (lesson 2). For text the usual end mark is the newline, because then a person with `nc` can speak the protocol: type, press Enter, done. So we exchange `;` for `\n`, and it works. Until somebody comes who ends a line differently, and your screen shows you two texts that look the same and aren't.

## The typewriter's lever

On an old typewriter a new line took two movements. The lever pushed the carriage back to the left, and then it turned the paper up by one line. Early computers kept both as separate characters:

| Character | In C++ | Byte | Movement |
|---|---|---|---|
| carriage return | `\r` | `0d` | back to the left |
| line feed, or newline | `\n` | `0a` | one line down |

Linux programs end a line with `\n` alone. Windows, and many protocols of the internet, HTTP among them, still use both: `\r\n`. You can't choose who calls you. So a decoder for lines accepts both kinds, and hands out the text without either.

## Where does the \r belong?

The rule sounds simple: cut at `\n`, then take one `\r` away from the end, if there is one. Two details are worth a look.

**The two bytes can arrive in two pieces.** You are at `red on\r`, and nothing more has come. Is the `\r` text, or the first half of an end mark? Nobody can know yet. So it stays on the table with the rest, and the question is asked when the `\n` is there.

**Only one, and only at the end.** A `\r` in the middle of a line is ordinary text, strange as it may be. In `red on\r\r\n` the second `\r` belongs to the end mark, and the first one belongs to the line. A decoder reports what was sent. It doesn't tidy up.

| On the table | Handed out |
|---|---|
| `red on\n` | `red on` |
| `red on\r` | nothing yet |
| `red on\r\n` | `red on` |
| `red\ron\r\n` | `red\ron` |
| `red on\r\r\n` | `red on\r` |

## See it in C++

`demos/line_ends.cpp` reads the same six pieces twice: with a decoder that knows only `\n`, and with one that knows both ends.

```cpp
// The same command from two kinds of sender: one ends a line with \n, the other with \r\n.
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

// Makes the invisible visible: a carriage return is printed as \r, a newline as \n.
std::string visible(std::string_view text) {
  std::string out;
  for (const char c : text) {
    if (c == '\r') {
      out += "\\r";
    } else if (c == '\n') {
      out += "\\n";
    } else {
      out += c;
    }
  }
  return out;
}

std::optional<std::string> take_line(std::string& table, bool knows_both_ends) {
  const std::size_t newline = table.find('\n');
  if (newline == std::string::npos) return std::nullopt;
  std::string_view line = std::string_view(table).substr(0, newline);
  if (knows_both_ends && line.ends_with('\r')) line.remove_suffix(1);
  const std::string result(line);   // a copy, because the next statement changes the table
  table.erase(0, newline + 1);
  return result;
}

void read_everything(bool knows_both_ends) {
  std::string table;
  for (const char* piece : {"red on\n", "red on\r", "\n", "\r\n", "red\ron\r\n", "red on\r\r\n"}) {
    table += piece;
    std::cout << "  feed " << visible(piece) << "\n";
    while (const auto line = take_line(table, knows_both_ends)) {
      std::cout << "      line [" << visible(*line) << "] "
                << (*line == "red on" ? "obeyed" : "unknown command") << "\n";
    }
  }
}

int main() {
  std::cout << "cuts at \\n and knows nothing else\n";
  read_everything(false);
  std::cout << "takes one \\r away as well\n";
  read_everything(true);
}
```

- `visible` is there for you. If you print a `\r` as it is, the cursor jumps to the left, and the rest is written over the beginning of the line. So the program shows it as two characters.
- `std::string_view` has the two tools for the job. `ends_with('\r')` asks, and `remove_suffix(1)` makes the view one character shorter. Nothing is copied.
- `result` is a copy, made **before** `erase`. The view `line` looks into `table`. After the `erase` it would look at something else (module 02).

## Run it

```text
pi@sentinel:~/course/code $ ./build/m09/line_ends
cuts at \n and knows nothing else
  feed red on\n
      line [red on] obeyed
  feed red on\r
  feed \n
      line [red on\r] unknown command
  feed \r\n
      line [\r] unknown command
  feed red\ron\r\n
      line [red\ron\r] unknown command
  feed red on\r\r\n
      line [red on\r\r] unknown command
takes one \r away as well
  feed red on\n
      line [red on] obeyed
  feed red on\r
  feed \n
      line [red on] obeyed
  feed \r\n
      line [] unknown command
  feed red\ron\r\n
      line [red\ron] unknown command
  feed red on\r\r\n
      line [red on\r] unknown command
```

In the first half the second command is refused, and that is a nasty mistake. If you print the line alone, you read `red on`, and your eyes say that it is the right command. The comparison says no, because this text has 7 characters. If you print `[red on\r] unknown command`, it gets stranger still: the cursor jumps back at the `\r`, the rest is written over the beginning, and all you see is `] unknown command`.

The second piece, `red on\r`, brings nothing in either half. The answer comes with the `\n` in the third piece.

Then look at the last two results at the bottom. `red\ron` and `red on\r` are still "unknown command", and that is right. They are not the command `red on`, and it isn't the decoder's job to guess.

> **Common mistake:** Cleaning up in `feed`: "I throw away every `\r` as it comes in, then I never see one." It is short, and it changes messages. `red\ron` becomes `redon`, and nobody finds out. The decoder may remove the end mark, and nothing else.

> **Common mistake:** Searching for `\r\n` as the end mark, because "the protocol says so". Then somebody comes with `nc` on Linux, which sends `\n`, and the decoder waits for ever for a `\r`.

> **Pi 4B limit:** Your Pi writes `\n`, your Windows laptop may write `\r\n`, and both are going to talk to the same device. A device has no user who could say "ah, that was the wrong key". It must cope with both, or it must say in its description which one it wants.

> **On the bench:** `nc` can play the other kind of sender. With `-C` it ends each line with `\r\n`. Send the same line both ways, and look at the bytes with `od` from module 04. Each `nc -l` serves one sender and ends, so begin in window A both times. **First A.** It waits:

```text
A: $ nc -N -l 127.0.0.1 9000 | od -A x -t x1z
```

Then B:

```text
B: $ echo 'led red on' | nc -N 127.0.0.1 9000
```

Now A shows the bytes, and ends:

```text
000000 6c 65 64 20 72 65 64 20 6f 6e 0a                 >led red on.<
00000b
```

**Start the same command in A again**, and let it wait. Then B, this time with `-C`:

```text
B: $ echo 'led red on' | nc -C -N 127.0.0.1 9000
```

And A:

```text
000000 6c 65 64 20 72 65 64 20 6f 6e 0d 0a              >led red on..<
00000c
```

The second time there is one byte more, `0d`, in front of the `0a`.

## Check yourself

1. The pieces are `ab`, `c\r`, `\nd`. What does the decoder hand out after each one?

<details><summary>Answer</summary>After <code>ab</code> nothing, and after <code>c\r</code> nothing, because there is no <code>\n</code> yet. After <code>\nd</code> the line <code>abc</code>, and then nothing more: <code>d</code> is unfinished.</details>

2. Your server prints each line in brackets, with its verdict behind it. On the screen stands `] unknown command`, and nothing in front of it. What do you suspect, and how do you check it?

<details><summary>Answer</summary>A <code>\r</code> at the end of the line. Print the line with <code>hexdump</code>, and look for <code>0d</code>.</details>

3. Why is the `\r` removed in `next`, and not already when it arrives?

<details><summary>Answer</summary>Only the byte after it decides what it is. In front of a <code>\n</code> it is half an end mark. In front of anything else it is text. That byte may arrive with the next piece.</details>

## Recap

- Lines end with `\n` or with `\r\n`. A good decoder takes both, and hands out neither.
- Cut at `\n`, then remove one `\r` from the end. Every other `\r` is text.
- If two texts look the same and compare as different, look at the bytes.

Each of these lines had an end, sooner or later. The next sender leaves it out, and that costs you more than a command.
