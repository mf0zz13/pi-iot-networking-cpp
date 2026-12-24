# A parser that can be interrupted

**Where we are.** `fetch` in lesson 2 could afford to sit and wait for the rest of an answer. A server on the event loop from module 13 cannot. Its handler gets whatever has arrived, perhaps half a header, and must return at once so that the other clients get their turn. The parser therefore has to be able to stop anywhere and carry on later.

## A recipe with a bookmark

Suppose you cook from a recipe and the doorbell rings every minute. You don't start again each time. You remember two things: which step you are in, and what is already in the bowl. When you come back, you continue from there.

A parser can work the same way. It keeps three things between two calls:

- the **state**: what it expects next,
- the **results so far**: the lines and body bytes it has already accepted,
- the **buffer**: bytes that have arrived but have not been used yet.

> **Key term — state machine:** code that is always in one of a few named states. The state decides what the next input means, and the input decides which state comes next.

The decoders from module 09 already had the interface: `feed` puts bytes in, `next` returns a complete message or `nullopt`. SNP needed no states. Its length sat at a fixed place, so `next` could look at the first 8 bytes and know everything. In HTTP you don't know how many headers will come, how long they are, or whether a length is among them. So the parser works its way forward and remembers where it is.

## The states of a request

```text
             line               empty line,
             arrived            Content-Length: n
 +-----------+     +---------+               +------+
 | StartLine | --> | Headers | ------------> | Body |
 +-----------+     +---------+               +------+
      ^             |  ^   |                    |
      |      header |  |   | empty line,        | n bytes
      |      line   +--+   | no body            | are there
      |                    v                    v
      |                 +----------------------------+
      +---------------- |            Done            |
        ready for the   +----------------------------+
        next request
```

| State | Needs | If it is not there yet |
|---|---|---|
| StartLine | one whole line | keep the bytes, return |
| Headers | one whole line, again and again, up to the empty one | keep the bytes, return |
| Body | as many bytes as are still missing | take what is there, count down, return |

Notice the difference between lines and bodies. Half a line is useless, so it stays in the buffer until its end arrives. Half a body is useful. The parser moves it into the result at once and only remembers how much is missing.

Every step has the same two outcomes. Either it consumes something and the machine moves on, or it reports "not yet" and changes nothing. If you keep to that, it no longer matters how TCP cuts the stream.

## See it in C++

To see the machine without the details of HTTP, `demos/parcels.cpp` uses a toy format. A line `SEND 5` announces five bytes, the bytes follow, then comes the next parcel. Two states are enough:

```cpp
// A parser that remembers how far it got. The format is a toy: a line "SEND <count>", then
// exactly <count> bytes, then the next parcel.
//   parcels [piece-size]        default 4
#include <algorithm>
#include <charconv>
#include <cstddef>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

#include "nk/bytes.hpp"

class ParcelParser {
 public:
  void feed(std::string_view piece) { buffer_ += piece; }

  // The next complete parcel, or nullopt if more bytes are needed.
  std::optional<std::string> next() {
    while (true) {
      switch (state_) {
        case State::Line: {
          const std::size_t end = buffer_.find('\n');
          if (end == std::string::npos) return std::nullopt;   // not yet; try again later
          left_ = read_count(buffer_.substr(0, end));
          buffer_.erase(0, end + 1);
          state_ = State::Contents;
          break;
        }
        case State::Contents: {
          const std::size_t count = std::min(left_, buffer_.size());
          contents_.append(buffer_, 0, count);
          buffer_.erase(0, count);
          left_ -= count;
          if (left_ > 0) return std::nullopt;                  // not yet, but nothing is lost
          state_ = State::Line;
          std::string finished;
          finished.swap(contents_);                            // contents_ is empty again
          return finished;
        }
      }
    }
  }

  std::string where() const {
    if (state_ == State::Line) return "Line, holding \"" + buffer_ + "\"";
    return "Contents, " + std::to_string(left_) + " bytes to go";
  }

 private:
  enum class State { Line, Contents };

  static std::size_t read_count(const std::string& line) {
    const std::string word = "SEND ";
    std::size_t count = 0;
    const char* const end = line.data() + line.size();
    if (!line.starts_with(word)) throw nk::ParseError("expected SEND");
    const auto result = std::from_chars(line.data() + word.size(), end, count);
    if (result.ec != std::errc{} || result.ptr != end) throw nk::ParseError("bad count");
    if (count > 1000) throw nk::ParseError("parcel is too big");
    return count;
  }

  State state_ = State::Line;
  std::string buffer_;        // arrived, not used yet
  std::string contents_;      // the part of this parcel that we already have
  std::size_t left_ = 0;      // the part that is missing
};

int main(int argc, char** argv) {
  const std::string stream = "SEND 5\nhelloSEND 0\nSEND 3\nabc";
  const std::size_t step = argc > 1 ? std::max(1, std::atoi(argv[1])) : 4;
  ParcelParser parser;
  for (std::size_t at = 0; at < stream.size(); at += step) {
    const std::string piece = stream.substr(at, step);
    parser.feed(piece);
    while (const auto parcel = parser.next()) std::cout << "  parcel: \"" << *parcel << "\"\n";
    std::string printable = piece;
    std::replace(printable.begin(), printable.end(), '\n', '~');   // ~ stands for the line end
    std::string where = parser.where();
    std::cout << "after \"" << printable << "\": " << where << "\n";
  }
}
```

Walk through `next()`:

- The outer `while (true)` keeps the machine going until it either has a parcel or runs out of bytes. One `feed` may contain several steps, or several parcels.
- `State::Line` looks for the end of the line. If it is missing, `return std::nullopt` leaves everything as it was. When the line is complete, it is taken out of the buffer, its count goes into `left_`, and the state changes.
- `State::Contents` takes the smaller of two numbers: what the parcel still needs, and what the buffer has. `std::min` is the heart of it. Too little, and we come back later. Too much, and the surplus stays in the buffer, because it belongs to the next parcel.
- When a parcel is finished, the state goes back to `Line` **before** the parcel is returned. The next call starts fresh.
- `contents_.append(buffer_, 0, count)` appends `count` characters of `buffer_`, starting at position 0.

- `read_count` throws `nk::ParseError`, the exception from module 04 (`nk/bytes.hpp`) for input that makes no sense. "Not yet" is no error and returns `nullopt`. "Never" is one and throws.

An empty parcel, `SEND 0`, needs no special case. The machine enters `Contents` with nothing missing and passes straight through.

> **Common mistake:** Calling `next()` once per `feed()`. If two messages arrive together, the second one sits in the buffer until more bytes come, which may be never. Always loop: `while (const auto message = parser.next())`.

## Run it

The number is the size of the pieces in which the stream arrives. `~` stands for a line end:

```text
$ ./build/m15/parcels 4
after "SEND": Line, holding "SEND"
after " 5~h": Contents, 4 bytes to go
  parcel: "hello"
after "ello": Line, holding ""
after "SEND": Line, holding "SEND"
  parcel: ""
after " 0~S": Line, holding "S"
after "END ": Line, holding "SEND "
after "3~ab": Contents, 1 bytes to go
  parcel: "abc"
after "c": Line, holding ""
```

Look at `after " 0~S"`. In that one piece the machine finished a line, passed through an empty parcel, returned it, and kept the `S` of the next line. Now give it everything at once, and then in pieces of 9:

```text
$ ./build/m15/parcels 100
  parcel: "hello"
  parcel: ""
  parcel: "abc"
after "SEND 5~helloSEND 0~SEND 3~abc": Line, holding ""
$ ./build/m15/parcels 9
after "SEND 5~he": Contents, 3 bytes to go
  parcel: "hello"
after "lloSEND 0": Line, holding "SEND 0"
  parcel: ""
after "~SEND 3~a": Contents, 2 bytes to go
  parcel: "abc"
after "bc": Line, holding ""
```

The parcels are the same each time. That is also how you test such a parser: take one stream, cut it into pieces of 1 byte, 2 bytes, 3 bytes and so on, and demand the same result every time. The lab's tests do exactly that.

## Two improvements for the real one

**A position instead of erasing.** `buffer_.erase(0, n)` moves all remaining characters to the front. After every line of a long request, that adds up. The lab's parser keeps a number, `position_`, that says how far it has read. It erases once, when the next piece is fed in. You will need the versions of the string functions that start somewhere in the middle:

| Call | Meaning |
|---|---|
| `buffer_.find('\n', position_)` | search from there on; the result still counts from 0 |
| `buffer_.substr(position_, n)` | `n` characters from there on |
| `body_.append(buffer_, position_, n)` | append `n` characters from there on |

**One machine for both directions.** Requests and responses differ only in the first line and in the rules for the body. The lab has one base class, `HttpParser`, which runs the machine. At the end of the headers it calls a virtual function, `choose_body()`. The request parser and the response parser each answer in their own way. You know the pattern from the pins in module 03.

> **Pi 4B limit:** The Pi has four cores, and your device has other work for them than waiting. If one thread had to read each message to its end, a single visitor with a poor Wi-Fi signal would hold up everybody else. An interruptible parser costs a few variables per visitor and lets one thread on one core serve them all.

> **On the bench:** Watch a request arrive in pieces. On the Pi, run `sudo tcpdump -i lo -A port 8080` in one window and `one_page` in another. In a third, type a request with `nc -C 127.0.0.1 8080`. Each Enter is a segment of its own. Then use curl: the whole request comes in one.

## Check yourself

1. The parser is in state Body with 10 bytes missing. A piece of 14 bytes arrives. What happens to the last 4?

<details><summary>Answer</summary>They stay in the buffer. They are the beginning of the next message, and the next call of <code>next()</code> looks at them.</details>

2. Why may the parser take half a body out of the buffer, but not half a line?

<details><summary>Answer</summary>Body bytes can be stored as they come; only their number matters. A line has no meaning until it is complete. With half a header name there is nothing you could do.</details>

3. Your parser works with curl and fails now and then with a phone. What do you test first?

<details><summary>Answer</summary>The same request in pieces of every size, beginning with 1 byte. curl sends small requests in one piece, and a phone on Wi-Fi may not.</details>

## Recap

- An interruptible parser remembers its state, its results so far, and the unused bytes.
- Each step either consumes something and moves on, or changes nothing and reports "not yet".
- After every `feed`, call `next` until it returns `nullopt`.

The toy parser is polite because its input is. The next lesson is about input that lies.
