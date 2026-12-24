# Lines: a delimiter, a decoder and a limit

**Where we are.** Lesson 1 showed that receives cut and glue messages, and that `read_line` from module 08 pays for its safety with one system call per byte. Now we build a program part that takes pieces of any size and gives back whole messages.

## A sorting table

Picture a table under the slot where the paper tape comes out. You tear off whatever is there and lay it on the table, joined to what already lies there. Then you ask: "Is there a complete message on the table?" If yes, you take it away and ask again. If no, you wait for more.

The table is the important part. A half message stays on it until the other half arrives. A receiver without a table has nowhere to keep the half, so it loses it.

> **Key term — streaming decoder:** an object that accepts a byte stream in pieces of any size, remembers what is unfinished, and returns complete messages one at a time.

## Two functions and one rule

Every streaming decoder in this course has the same two functions.

| Function | Job | Never does |
|---|---|---|
| `feed(data)` | stores what arrived | judge the data |
| `next()` | returns one complete message, or `std::nullopt` for "I need more" | block, or wait for the network |

And one rule for the caller: after every `feed`, call `next` **until it returns nullopt**.

```text
      +--> recv_some ---> 0 bytes? ---> the peer closed
      |        |
      |        v
      |    feed(piece)
      |        |
      |        v
      |    next() ---- a message ---> handle it --+
      |        |  ^                               |
      |     nullopt +-----------------------------+
      |        |
      +--------+
```

The inner loop is there for glued messages. The outer loop is there for cut ones. The decoder itself never touches a socket, which makes it easy to test: a test can feed it anything.

> **Common mistake:** Writing `if (auto message = decoder.next())` instead of `while`. If two messages arrived together, the second one stays on the table until more data comes. With commands for a device, that can be minutes later, or never.

## See it in C++

This decoder reads records that end with `;`. Your lab does the same job for lines, which have two complications we discuss below.

```cpp
// A streaming decoder: pieces go in, whole records come out.
// Every record ends with ';'.
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

#include "nk/bytes.hpp"

class RecordDecoder {
 public:
  explicit RecordDecoder(std::size_t max_record) : max_record_(max_record) {}

  // Take whatever the network delivered. Decide nothing yet.
  void feed(std::string_view piece) { buffer_ += piece; }

  // One complete record, or nullopt: "I need more data".
  std::optional<std::string> next() {
    const std::size_t end = buffer_.find(';');
    // With no ';' yet, everything that waits belongs to one unfinished record.
    const std::size_t length = end == std::string::npos ? buffer_.size() : end;
    if (length > max_record_) throw nk::ParseError("record too long");
    if (end == std::string::npos) return std::nullopt;

    std::string record = buffer_.substr(0, end);
    buffer_.erase(0, end + 1);   // the record and its ';'
    return record;
  }

 private:
  std::string buffer_;
  std::size_t max_record_;
};

int main() {
  RecordDecoder decoder(12);
  for (const char* piece : {"re", "d on;gree", "n off;;yellow on;bl", "ink and never stop"}) {
    std::cout << "feed [" << piece << "]\n";
    decoder.feed(piece);
    try {
      while (const auto record = decoder.next()) {
        std::cout << "    record [" << *record << "]\n";
      }
      std::cout << "    needs more data\n";
    } catch (const nk::ParseError& problem) {
      std::cout << "    refused: " << problem.what() << "\n";
    }
  }
}
```

Walk through `next()`:

- `find(';')` gives the position of the delimiter, or `std::string::npos` for "not found".
- `length` is the size of the record so far. If there is no `;` yet, the whole buffer is one unfinished record.
- The limit is checked **before** we decide to wait. More about that in a moment.
- `substr` copies the record out. `erase` removes the record **and** its delimiter. Forget the `+ 1`, and the leftover `;` turns into an extra empty record.
- `ParseError` comes from your `nk/bytes.hpp` (module 04). It means "data from outside is not what it should be".

## Run it

```text
pi@sentinel:~/course/code $ ./build/m09/record_decoder
feed [re]
    needs more data
feed [d on;gree]
    record [red on]
    needs more data
feed [n off;;yellow on;bl]
    record [green off]
    record []
    record [yellow on]
    needs more data
feed [ink and never stop]
    refused: record too long
```

The first piece, `re`, produces nothing and is not lost. The third piece finishes one record and contains two more, one of them empty. An empty record is a legal message with nothing in it. Whether it makes sense is a question for the program, not for the decoder.

The last piece has no `;` at all, and the decoder refuses it. Why not wait?

## The limit is part of the protocol

Suppose we wait. The peer sends letters and never a `;`. The buffer grows with every receive. Nothing is wrong yet from the decoder's point of view, because the delimiter might be the next byte. It keeps waiting until the memory of the Pi is full.

The peer does not have to be evil for this. A program that speaks a different protocol and connects to the wrong port does it, too.

So the decoder needs a longest allowed record, and it must apply the limit to **unfinished** records as well. If the unfinished part is already too long, no future byte can repair it.

> **Pi 4B limit:** Your Pi has between 1 and 8 GB of memory, shared by everything that runs on it, and the finished device has to run for months. One client that never finishes its line must cost kilobytes, not gigabytes. `LineDecoder` in the lab allows 4096 characters unless you say otherwise.

## From records to lines

A line-based protocol uses the newline, `\n`, as its delimiter. It is the oldest and friendliest choice: with `nc` from module 06 you type a line, press Enter, and have spoken the protocol. Two details need care.

**Two kinds of ending.** Linux programs end a line with `\n`. Windows programs and many internet protocols use two bytes, `\r\n` (carriage return, then line feed). A decoder for lines should accept both, and return the text without either.

The two bytes can arrive in different pieces, so look at what may be waiting:

| Waiting on the table | Meaning | Text so far |
|---|---|---|
| `red on` | unfinished | `red on` |
| `red on\r` | unfinished; the `\r` is perhaps half of an ending | `red on` |
| `red on\r\n` | complete | `red on` |
| `red on\n` | complete | `red on` |

So the rule is: take the text before `\n`, or everything if there is no `\n` yet. Then remove one `\r` from its end, if there is one. `std::string_view` has the two tools for that: `ends_with('\r')` answers the question, and `remove_suffix(1)` makes the view one character shorter without copying anything.

**What counts towards the limit.** The limit is about the text, not about the ending. With a limit of 6, all four rows of the table are fine. Therefore remove the `\r` first and compare afterwards. If you compare first, `red on\r\n` is refused although `red on\n` is accepted, and only your friends with Windows laptops notice.

An unfinished line gets the same treatment, with one consequence. With a limit of 6, `red on\r` is not an error yet: if `\n` comes next, everything was fine. If `x` comes next, the `\r` was ordinary text after all, the line now has 8 characters, and the decoder refuses it. A `\r` in the middle of a line always stays where it is.

## Where lines stop being enough

A delimiter may never occur inside a message. For typed commands this is easy to promise. For binary data it is not. In module 05 your TMP102 sent its temperature as two raw bytes. At exactly 10 °C those bytes are `0a 00`, and `0a` is the newline. Send them inside a line, and your protocol breaks whenever the room is at ten degrees.

You could write all numbers as text. Many protocols do, and for small devices it is often a good decision. The other way out is to stop searching for an end at all, and say in advance how long the message is.

## Check yourself

1. A line decoder gets the pieces `ab`, `c\r`, `\nd`. What does `next()` return after each one?

<details><summary>Answer</summary>After <code>ab</code>: nullopt. After <code>c\r</code>: nullopt, because the <code>\n</code> has not arrived. After <code>\nd</code>: the line <code>abc</code>, and on the next call nullopt, because <code>d</code> is unfinished.</details>

2. The limit is checked only when the delimiter has been found. What can a peer do?

<details><summary>Answer</summary>Send bytes for ever without a delimiter. The check never runs and the buffer grows until the memory is full.</details>

3. Why does `feed` not throw an error when the data is bad?

<details><summary>Answer</summary>Good messages may be waiting in front of the bad part. With the judgement in <code>next()</code>, the caller still gets those, in order, and the error comes exactly where the bad data starts.</details>

## Recap

- A streaming decoder has a table: `feed` puts bytes on it, `next` takes whole messages off it.
- Call `next` until it returns nullopt.
- An unfinished message needs a limit, too. Otherwise a peer can fill the memory by never finishing.

Next you replace the search for an end with a number at the front, and read a real binary frame byte by byte.
