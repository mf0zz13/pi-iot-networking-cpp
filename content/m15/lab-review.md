# Lab walkthrough: http.hpp and json.hpp

If `./check.sh 15` passes with and without `SAN=1`, your version is right, whatever it looks like. Compare the decisions. The complete files are in `m15-http-json/lab/solution/include/nk/`.

## TODO 1: serialize_message

```cpp
// The part that requests and responses have in common.
inline std::string serialize_message(std::string start_line, const Headers& headers,
                                     const std::string& body, bool with_body) {
  std::string out = std::move(start_line) + "\r\n";
  for (const auto& [name, value] : headers) {
    // We describe the body ourselves, so that the description is always true.
    if (equals_ignore_case(name, "Content-Length")) continue;
    if (equals_ignore_case(name, "Transfer-Encoding")) continue;
    // A line break inside a value would let whoever supplied it add headers of their own.
    if (!is_token(name) || !is_printable(value)) {
      throw std::invalid_argument("HTTP: illegal character in header " + name);
    }
    out += name + ": " + value + "\r\n";
  }
  if (with_body) out += "Content-Length: " + std::to_string(body.size()) + "\r\n";
  out += "\r\n";
  if (with_body) out += body;
  return out;
}
```

The start line arrives finished. Then two headers are skipped, because they describe the body and we can count it ourselves. Whoever builds a response cannot get the length wrong any more, and that removes a whole class of bugs.

The check in the middle is the one from lesson 4, on the way out. It throws `std::invalid_argument`, not `ParseError`: a line end in a header that we are about to send is our own mistake.

**Wrong version 1:** skip only the exact spelling, `if (name == "Content-Length")`. The test puts `content-length: 999` in:

```text
  got      "PUT /led HTTP/1.1\r\ncontent-length: 999\r\nContent-Length: 2\r\n…
  expected "PUT /led HTTP/1.1\r\nContent-Length: 2\r\n\r\non"
```

Two lengths in one message: we would have built the attack of lesson 4 ourselves.

**Wrong version 2:** `if (with_body && !body.empty())` in front of the `Content-Length` line, because an empty body seems to need no length.

```text
  got      "GET / HTTP/1.1\r\nAccept: text/plain\r\nHost: pi\r\n\r\n"
  expected "GET / HTTP/1.1\r\nAccept: text/plain\r\nHost: pi\r\nContent-Length: 0\r\n\r\n"
```

For a `GET` the difference is harmless, as you know from lesson 2. For a response it is not. The client of an empty 200 would wait for a body until the connection closes. `with_body` is about something else: the status codes 1xx, 204 and 304, which never have a body and therefore get no length.

## TODO 2: take_line

```cpp
  // The next line without its CR LF, or nullopt if its end has not arrived yet.
  std::optional<std::string> take_line() {
    const std::size_t end = buffer_.find('\n', position_);
    const std::size_t length = (end == std::string::npos ? buffer_.size() : end) - position_;
    if (line_bytes_ + length > kMaxHead) throw ParseError("HTTP: headers are too long");
    if (end == std::string::npos) return std::nullopt;
    // Be strict: lines end with CR LF, and neither may appear alone. If this parser and a proxy
    // in front of it disagree on where a line ends, an attacker can hide one request inside
    // another ("request smuggling").
    if (length == 0 || buffer_[end - 1] != '\r') throw ParseError("HTTP: line without CR LF");
    std::string line = buffer_.substr(position_, length - 1);
    if (!is_printable(line)) throw ParseError("HTTP: control character in a line");
    line_bytes_ += length + 1;
    position_ = end + 1;
    return line;
  }
```

This function decides how strict the parser is. Follow the order of the checks.

1. **Where is the end?** `find` starts at `position_`, but its result counts from the beginning of the buffer. So `length` is a difference in both cases.
2. **Too long?** This comes before "not yet". `line_bytes_` holds all earlier lines of the message, so the limit is for the headers as a whole.
3. **Not yet?** Nothing has been changed so far, and the function can be called again later.
4. **Correct line end?** `length == 0` is checked first. Without it, `buffer_[end - 1]` could look at a character in front of the line, or in front of the whole buffer.
5. **Nothing strange inside?** Only now does the line count as read.

**Wrong version 1:** swap checks 2 and 3. It looks tidier, and it opens the door to a client that never sends a line end:

```text
  17,000 bytes and no end of line in sight: expected ParseError,
  but next() returned nullopt (it waits for more) …
```

**Wrong version 2:** be friendly and accept `\n` alone. The test answers `a line that ends with \n alone: expected ParseError, but next() accepted …`. Friendly parsers are what request smuggling lives on.

**Wrong version 3:** forget `line_bytes_ += length + 1`. Then each line is limited, but not their number. The test with 2,000 short headers catches it.

## TODO 3: the two states in advance

```cpp
        case State::StartLine: {
          const auto line = take_line();
          if (!line) return false;
          if (line->empty()) break;   // the standard asks us to skip empty lines here
          start_line_ = *line;
          state_ = State::Headers;
          break;
        }
        case State::Headers: {
          const auto line = take_line();
          if (!line) return false;
          if (line->empty()) state_ = choose_body();
          else add_header(*line);
          break;
        }
```

Both states begin in the same way: take a line or give up for now. `return false` leaves `state_` as it is, and that is the bookmark from lesson 3.

`break` leaves the `switch`, not the loop. The outer `while` looks at `state_` again and carries on. For an empty line before the start line, that means trying again in the same state.

When the headers are over, the machine does not decide by itself what comes next. It asks `choose_body()`, and requests and responses answer differently.

**A wrong version people write:** no special treatment of empty lines at the start. Every normal test passes. The test with two leading empty lines reports `HTTP: bad request line`. Some old clients send an extra line end after a body, and the next request on that connection would fail for no visible reason.

## TODO 4: choose_body

```cpp
  State choose_body() override {
    check_request_line();
    // We could decode chunks. But a body whose length is given in two ways is the classic way
    // to smuggle a request, and our clients never need it, so there is less to get wrong.
    if (headers_.contains("Transfer-Encoding")) {
      throw ParseError("HTTP: chunked requests are not supported");
    }
    const auto length = headers_.find("Content-Length");
    return length == headers_.end() ? State::Done : body_with_length(length->second);
  }
```

`check_request_line()` was given. Then come the two rules for requests: `Transfer-Encoding` is refused, and without a length there is no body.

Compare it with the response parser's version further down in the file. There, the codes that never have a body come first, 1xx among them. After that, a missing length means "until the connection closes". The same situation has a different meaning, and that is why this one function is virtual.

**A wrong version people write:** ignore `Transfer-Encoding`, because "nobody sends it". Then a chunked request appears to have no body, and its chunks are read as the next request. The test sees that such a request is accepted.

## TODO 5: add_header

```cpp
  void add_header(const std::string& line) {
    const std::size_t colon = line.find(':');
    // is_token() also refuses "Name : x" and lines that begin with a space. Both are old
    // tricks to make two parsers see different headers.
    if (colon == std::string::npos || !is_token(line.substr(0, colon))) {
      throw ParseError("HTTP: bad header line");
    }
    const std::string name = line.substr(0, colon);
    const std::size_t first = line.find_first_not_of(" \t", colon + 1);
    const std::size_t last = line.find_last_not_of(" \t");
    const std::string value =
        first == std::string::npos ? "" : line.substr(first, last - first + 1);

    const auto [it, is_new] = headers_.emplace(name, value);
    if (is_new) return;
    if (equals_ignore_case(name, "Content-Length") || equals_ignore_case(name, "Host")) {
      // Which one counts? There is no safe answer to that, so refuse.
      if (it->second != value) throw ParseError("HTTP: conflicting " + name + " headers");
      return;
    }
    it->second += ", " + value;   // for all others, repeating a header means a list
  }
```

`is_token` does more than it seems. It refuses an empty name, a space before the colon, and a line that begins with a space.

For the value, `first` searches from the colon on. If there is only space, it is `npos` and the value is empty. `last` cannot be a problem in the other case, because at least one visible character exists.

`emplace` stores the header if the name is new, and says so. If not, `it->second` is the value from before. For `Host` and `Content-Length` a second, different value is refused. All others grow into a list.

**Wrong version 1:** `line.rfind(':')`, the last colon. It works until a value contains one, and `Host: pi:8080` does. The test then reports `HTTP: bad header line`.

**Wrong version 2:** `headers_[name] = value;`. It is short and overwrites silently. The test finds `"A" was 3, expected 1, 2, 3`. For `Content-Length`, silently using the last one is exactly what an attacker hopes for.

## TODO 6: parse_size

```cpp
  // Digits only. A sign, a space or "5, 5" is not a size, and one that does not fit is no size
  // either.
  static std::size_t parse_size(std::string_view text, int base) {
    std::size_t value = 0;
    const char* end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, value, base);
    if (text.empty() || result.ec != std::errc{} || result.ptr != end) {
      throw ParseError("HTTP: bad body size");
    }
    return value;
  }
```

You know this from `length_check`. The same function serves both number systems: 10 for `Content-Length`, 16 for chunk sizes.

**A wrong version people write:** no comparison with `end`. `from_chars` reads the `5` of `5x`, reports success and stops. The test: `bad Content-Length: expected ParseError, but next() accepted …`.

## TODO 7: the limit, and the body

```cpp
  void check_body_limit() const {
    if (body_left_ > kMaxBody - body_.size()) throw ParseError("HTTP: body is too long");
  }
```

```cpp
  // Moves body bytes from the buffer to body_. True = all of them have arrived.
  bool take_body() {
    check_body_limit();
    const std::size_t count = std::min(body_left_, buffer_.size() - position_);
    body_.append(buffer_, position_, count);
    position_ += count;
    body_left_ -= count;
    return body_left_ == 0;
  }
```

The first line of `take_body` was given: check the limit before you take anything. For a `Content-Length` of 1 MiB plus 1, the exception comes while not one byte of the body has arrived.

`take_body` is `State::Contents` from the parcel demo, with a position in place of `erase`. It works for whole bodies and for single chunks, because both are "`body_left_` bytes from here on".

**Wrong version 1:** `body_.size() + body_left_ > kMaxBody`. It reads naturally, and with `Content-Length` it even works, since `body_` is still empty then. With chunks it does not. After 5 bytes, a chunk of `FFFFFFFFFFFFFFFE` gives the sum 3:

```text
  5 bytes, then a chunk so large that adding 5 overflows:
  expected ParseError, but next() returned nullopt
```

**Wrong version 2:** take everything in the buffer, without `std::min`. The body swallows the next request. Three tests fail, the first with `this request is complete, but next() returned nullopt`: more was taken than was missing, and `body_left_` wrapped round.

**Wrong version 3:** forget `body_left_ -= count`. Bodies in one piece pass. `in pieces of 1 bytes: got "", …` shows why the tests cut the stream in every possible way.

## TODO 8: json_escape

```cpp
inline std::string json_escape(std::string_view text) {
  std::string out;
  for (const char c : text) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        // char is signed on a PC and unsigned on the Pi. Convert it, or 'é' would count as a
        // control character on one of the two.
        if (const auto byte = static_cast<unsigned char>(c); byte < 0x20) {
          constexpr char hex[] = "0123456789abcdef";
          out += "\\u00";
          out += hex[byte >> 4];
          out += hex[byte & 0x0F];
        } else {
          out += c;
        }
    }
  }
  return out;
}
```

Five characters have short forms. The `default` branch handles the rest: control characters as `\u00XX`, everything else unchanged.

**A wrong version people write:** `if (c < 0x20)` with the plain `char`. On the Pi all tests pass, because `char` is unsigned there. On a PC, the bytes of `°` are negative and turn into nonsense. It is a bug that waits until somebody else compiles your code. If you work on the Pi, no test can show it to you, so the rule has to come from you: convert before you compare.

Another one is forgetting the backslash itself. `C:\temp` then contains `\t`, and the reader sees a tab.

## TODO 9: object

```cpp
  std::map<std::string, std::string> object() {
    std::map<std::string, std::string> result;
    skip_space();
    expect('{');
    skip_space();
    if (peek() == '}') {
      ++position_;
    } else {
      do {
        skip_space();
        std::string key = string();
        skip_space();
        expect(':');
        skip_space();
        // Two programs that read the same text may disagree on which duplicate counts.
        // Refusing is safer than guessing.
        if (!result.emplace(key, value()).second) fail("duplicate key");
        skip_space();
      } while (accept(','));
      expect('}');
    }
    skip_space();
    if (position_ != text_.size()) fail("extra text after the object");
    return result;
  }
```

Read it aloud: a brace, then either the closing brace or members separated by commas, then a brace, then nothing. It has the form of `list()` from lesson 5. `string()` and `value()` were given, and they refuse nested values.

`result.emplace(key, value()).second` stores the pair and tells you whether the key was new.

**Wrong version 1:** `result[key] = value();`. With `{"on":true,"on":false}`, our program would take the last one. Another program might take the first. The test expects a refusal.

**Wrong version 2:** `while (peek() != '}')` around the members. A comma before the brace is then accepted: `expected ParseError, but this was accepted: {"a":1,}`.

**Wrong version 3:** no check for text behind the object. `{"a":1}x` passes, and with it any message that was glued together wrongly.

## What the given server does with it

Look at `receive` in `bench_api.cpp`. It has three points in common with your parser's rules. It calls `next()` in a loop, because one packet may hold several requests. It answers a `ParseError` with 400 and closes, because the parser has lost its place. And after `close_after_flush` it returns at once, for the reason you know from the tutorial.

> **Pi 4B limit:** `max_visitors` is 32 here as well, and now each visitor may bring 1 MiB. That is 32 MiB in the worst case. If you ever raise one of the two numbers, do the multiplication first.

## Where this goes next

- **Module 16** puts encryption underneath. The parser does not notice: it gets the same bytes from a different kind of stream.
- **Module 17** sends readings through MQTT, a protocol made for small devices. The payloads are the flat JSON objects of `json.hpp`.
- **Module 21** reads the description of a software update with `parse_flat_json`. A parser that refuses doubtful input is then the first line of defence for your device.
- **Module 22** gives Sentinel its local status page, with `HttpRequestParser` on the event loop.
