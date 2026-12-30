# Lab walkthrough: `nk/bytes.hpp`

Keep your own version open beside this text. If your tests pass and your code looks different, compare the reasons and not the letters. Passing tests are strong evidence and no proof, so check your version against the seven requirements too. The complete solution is in `m04-bytes/lab/solution/include/nk/bytes.hpp`. The failure messages below are real: each wrong version was built and tested on a Pi 4B.

## What was given: names and outlines

```cpp
using Bytes = std::vector<std::uint8_t>;          // owns its bytes
using ByteView = std::span<const std::uint8_t>;   // only looks at bytes that somebody else owns

// Thrown when data from outside (a socket, a sensor, a file) is not what it should be.
struct ParseError : std::runtime_error {
  using std::runtime_error::runtime_error;
};
```

`using Bytes = …` gives a type a second, shorter name. The two names carry the difference that matters: who owns the bytes. The writer owns a `Bytes`. The reader has a `ByteView` and a finger:

```cpp
explicit ByteReader(ByteView data) : data_(data) {}      // does not copy: keep the data alive

ByteView data_;
std::size_t position_ = 0;
```

## TODO 1 and 2: numbers, most significant byte first

```cpp
ByteWriter& u8(std::uint8_t v) {
  data_.push_back(v);
  return *this;
}
ByteWriter& u16(std::uint16_t v) {
  return u8(static_cast<std::uint8_t>(v >> 8)).u8(static_cast<std::uint8_t>(v));
}
ByteWriter& u32(std::uint32_t v) {
  return u16(static_cast<std::uint16_t>(v >> 16)).u16(static_cast<std::uint16_t>(v));
}
ByteWriter& u64(std::uint64_t v) {
  return u32(static_cast<std::uint32_t>(v >> 32)).u32(static_cast<std::uint32_t>(v));
}
```

One idea, three times. `u16` hands over its high byte and then its low byte. `u32` hands over its high *half* and then its low half, and `u64` does it again. The byte order is decided in one line, in `u16`. If that line is right, the other two only have to get their halves right.

The cast `static_cast<std::uint8_t>(v)` keeps the lowest eight bits. That is the cut we want, and the cast says so.

Each function returns `*this`, by way of `u8`. So the chain works, and a message reads like the description of its format.

**A wrong version people write:** low byte first. In a test that writes with your writer and reads with your reader, both could have the same mistake, and it would pass. This test compares with bytes worked out by hand:

```text
hex(ByteWriter().u16(0x012C).view()) was 2c 01, expected 01 2c
```

## TODO 3: raw bytes and text

```cpp
// v must not look at this writer's own bytes: they may move while the vector grows. Copy them first.
ByteWriter& bytes(ByteView v) {
  data_.insert(data_.end(), v.begin(), v.end());
  return *this;
}
ByteWriter& text(std::string_view v) {   // the same rule as for bytes()
  data_.insert(data_.end(), v.begin(), v.end());
  return *this;
}

std::size_t size() const { return data_.size(); }
ByteView view() const { return data_; }                  // valid until the next write
Bytes take() { return std::exchange(data_, Bytes{}); }   // hand over the bytes, start again empty
```

The two bodies are the same, because text is bytes. When a `char` goes into a vector of `std::uint8_t`, it is converted, and the pattern `c3` stays `c3`, on a PC as well as on the Pi. That is the cast from lesson 6, done by the vector.

**A wrong version people write:** `text` puts the length in front, "because the reader needs it". The test says `was 02 68 69, expected 68 69`. The reader does need it. But some formats use one byte for the length and others two, and the writer can't know which. So the caller decides, and the caller also has to make sure that the length fits:

```cpp
if (name.size() > 255) throw std::invalid_argument("a name has at most 255 bytes");
w.u8(static_cast<std::uint8_t>(name.size())).text(name);
```

Don't leave the first line out. `u8` takes a `std::uint8_t`, so a size of 300 would be cut down to 44 on the way in, and with our warning flags the compiler says nothing even without the cast. Then 300 bytes follow a length that says 44: a lie, as in lesson 10, told by our own program. `report.cpp` has the same check.

`view()` and `take()` were given. A view is only good until the next write, because the vector may then move its bytes, as in module 02. That includes the write that is just running: `w.bytes(w.view())` hands the vector a piece of itself to append, and the standard doesn't allow that. To repeat what is already there, copy it first:

```cpp
const nk::ByteView seen = w.view();
const nk::Bytes copy(seen.begin(), seen.end());
w.bytes(copy);
```

`take` hands over the vector itself, with the `std::exchange` that you know from there.

## TODO 4: the one check

```cpp
ByteView bytes(std::size_t n) {
  // Compare with remaining(). Writing position_ + n > size could overflow for a hostile n.
  if (n > remaining()) throw ParseError("message ends too early");
  const ByteView result = data_.subspan(position_, n);
  position_ += n;
  return result;
}

std::size_t remaining() const { return data_.size() - position_; }
std::size_t position() const { return position_; }
```

These lines protect every message format in the rest of the course. Check, take, move, in this order:

1. **Compare `n` with what is left.** This is D from lesson 10. `remaining()` can't wrap, because `position_` moves only after a check that has passed.
2. **Throw before anything changes.** After an exception the reader is exactly as it was. The caller can print the position, or try something shorter.
3. **Return a view and not a copy.** The price is known from module 02: the data has to live as long as the view is used.

Three wrong versions, and what the tests say:

| Wrong version | What the test says |
|---|---|
| `if (position_ + n > data_.size())` | `bytes(18446744073709551615) at position 1, with 2 byte(s) left, was accepted` |
| `if (n >= remaining())` | `bytes(3) was refused, but 3 byte(s) were left` |
| `position_ += n;` before the check | `threw, but moved the position to 4` |

The first passes twelve of the thirteen tests. After the wrong check, `position_ += n` wraps too, and the reader stands at the start of the message again. Farther along in a message, other huge numbers get through, and the view reaches far outside the data.

The third looks harmless, because it does throw. But now the position is 4 in a message of 3 bytes. The next `remaining()` calculates 3 − 4, gets a gigantic number, and from then on every check passes. One failed read has switched off the protection.

## TODO 5: a number of any size

```cpp
// Big-endian: the first byte is the most significant, so every further byte pushes the
// earlier ones up by 8 bits.
std::uint64_t number(std::size_t size) {
  std::uint64_t value = 0;
  for (const std::uint8_t b : bytes(size)) value = value << 8 | b;
  return value;
}

std::uint8_t u8() { return static_cast<std::uint8_t>(number(1)); }
std::uint16_t u16() { return static_cast<std::uint16_t>(number(2)); }
std::uint32_t u32() { return static_cast<std::uint32_t>(number(4)); }
std::uint64_t u64() { return number(8); }
```

This is "4, 7, 2" from lesson 7. For `01 2c`, `value` is first 0, then `0x01`, then `0x012c`.

`bytes(size)` runs once, before the loop starts, and does the check for the whole number. So a number that is cut off throws, and the position doesn't move. We wrote no extra code for that.

**A wrong version people write:** each byte with a check of its own, `bytes(1)[0]` in a loop. All numbers come out right. But a `u32` with only three bytes left takes those three before it throws:

```text
test_bytes.cpp:153: r.position() was 3, expected 0
```

**Another one:** move each byte to its final place, with `value |= b << shift`. Up to `u32` it works, and for `u64` the test reports `was 18446744073441116162, expected 17293822569102704642`. That is lesson 4: `b` becomes an `int` of 32 bits, and is then shifted by up to 56. `SAN=1` tells you so directly. If you prefer this style, write `std::uint64_t{b} << shift`.

## TODO 6: sign extension for any width

```cpp
// Interpret the lowest `bits` bits of `value` as a two's complement number.
// Example: a 12-bit sensor value 0xFFF means -1, not 4095.
inline std::int32_t sign_extend(std::uint32_t value, unsigned bits) {
  if (bits < 1 || bits > 32) throw std::invalid_argument("sign_extend: bits must be 1..32");
  const std::uint32_t sign = 1u << (bits - 1);
  value &= (sign << 1) - 1;   // drop anything above the number (for 32 bits this keeps all)
  // Flipping the sign bit and subtracting it again leaves positive numbers unchanged and
  // moves negative ones down by 2^bits. Unsigned arithmetic may wrap; signed may not.
  return static_cast<std::int32_t>((value ^ sign) - sign);
}
```

Your version probably follows the pencil rule from lesson 5, in 64 bits. It is equally right, and some people find it clearer:

```cpp
const std::int64_t range = std::int64_t{1} << bits;   // 2 to the power of bits
std::int64_t result = value & (range - 1);
if (result >= range / 2) result -= range;
return static_cast<std::int32_t>(result);
```

The library's version does it without an `if`. `sign` is the sign bit of the field, `0x800` for 12 bits. Here is the last line for four bits, where `sign` is 8:

| Pattern | Value | after `^ 8` | after `- 8`, still unsigned | after the cast to `std::int32_t` |
|---|---|---|---|---|
| `0111` | 7 | 15 | 7 | 7 |
| `0000` | 0 | 8 | 0 | 0 |
| `1111` | 15 | 7 | 4294967295 | −1 |
| `1000` | 8 | 0 | 4294967288 | −8 |

In the last two rows, 7 − 8 and 0 − 8 go below zero. An unsigned number can't do that, so it wraps, like the counter in lesson 5. 4294967295 is `ffffffff`, all ones. The subtraction has produced the right **pattern**, and only the cast reads it with a sign. On paper you would write −1 at once. In C++ these are two steps.

The mask is built with `sign << 1`, and not with `1u << bits`, for the sake of the width 32. There, `sign << 1` pushes the only 1 out at the top, which is allowed, and leaves 0. 0 − 1 without a sign is all ones: exactly the mask we need.

**A wrong version people write:** `value &= (1u << bits) - 1;`. It works from 1 to 31. For 32, the shift is undefined. On our Pi it was a shift by nothing (lesson 4), so the mask became 0:

```text
nk::sign_extend(0x7FFFFFFF, 32) was 0, expected 2147483647
```

**Another one:** throwing a `ParseError` for a width of 33. The test asks for `std::invalid_argument`. The width comes from a line in somebody's program, and no message from outside is to blame.

## TODO 7: the hexdump

```cpp
// Sixteen bytes per line: offset, hex, then the printable characters.
//   0000  4e 4b 01 03 00 00 00 02  68 69                    |NK......hi|
inline std::string hexdump(ByteView data) {
  const char* const digits = "0123456789abcdef";
  std::string out;
  for (std::size_t start = 0; start < data.size(); start += 16) {
    for (int shift = 12; shift >= 0; shift -= 4) out += digits[(start >> shift) & 0xF];
    out += "  ";
    std::string printable;
    for (std::size_t i = start; i < start + 16; ++i) {
      if (i == start + 8) out += ' ';
      if (i >= data.size()) {
        out += "   ";   // keep the last line's right-hand column aligned
        continue;
      }
      const std::uint8_t b = data[i];
      out += digits[b >> 4];
      out += digits[b & 0xF];
      out += ' ';
      printable += (b >= 0x20 && b <= 0x7E) ? static_cast<char>(b) : '.';
    }
    out += " |" + printable + "|\n";
  }
  return out;
}
```

- **The offset** is a field of 16 bits, taken apart into four nibbles from the top: shift down, then mask.
- **The inner loop always runs 16 times,** also when only six bytes are left. A cell without a byte adds three spaces, and that keeps the text column in its place.
- **The text column** grows in a string of its own, because it can only follow after all the hex.

**A wrong version people write:** only the lower limit, on a plain `char`:

```cpp
const char c = static_cast<char>(b);
printable += c >= 0x20 ? c : '.';
```

On a PC, `ff` becomes −1 there, and so it turns into a dot. Only the rare `7f` slips through. On the Pi, `ff` stays 255 and passes. The test spells out what would have gone to your terminal:

```text
        yours    0000  1f 20 7e 7f 80 ff         …         |. ~\x7f\x80\xff|\n
        expected 0000  1f 20 7e 7f 80 ff         …         |. ~...|\n
```

(Shortened in the middle.) That is lesson 6 in one line of code.

## The helpers that were given

```cpp
// Look at text as bytes. No copy, so the text must outlive the view.
inline ByteView as_bytes(std::string_view text) {
  return {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()};
}

inline std::string to_text(ByteView bytes) { return std::string(bytes.begin(), bytes.end()); }
```

`reinterpret_cast` tells the compiler to look at the same memory as another type. Lesson 8 warned about doing that with a struct. In general C++ forbids it, also for two types of the same size. There is a short list of exceptions: through `char`, `unsigned char` or `std::byte` you may look at the bytes of any object. On our machines `std::uint8_t` is a second name for `unsigned char`, and that is why this line is allowed. The equal width is not the reason. This is the only place in the header that does it, so your own code never has to.

## Where this header goes next

| Module | Uses it for |
|---|---|
| 05 | two bytes from the temperature sensor, with a signed number of 12 bits: `sign_extend(…, 12)` |
| 09 | the course's own protocol: a header of 8 bytes, then the content |
| 11 | DNS messages from servers that you don't control: `ParseError` earns its place |
| 17 | MQTT packets, byte by byte |
| 18 | Ethernet and IP headers from the live network |

From now on, `Bytes` in a function's signature means "I own these", and `ByteView` means "I look at these". A `ParseError` means that data from outside is damaged. A system call that failed is still a `std::system_error`, from `throw_errno`. So a program can tell them apart, and react: drop the damaged message, but repair or reopen the broken connection.

Keep your sheet of paper. In module 05 the two bytes come from a real sensor on your breadboard, and the first decoding is done by hand again.
