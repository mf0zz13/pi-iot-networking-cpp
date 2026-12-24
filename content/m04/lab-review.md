# Lab walkthrough: `nk/bytes.hpp`

Your version may look different and still be right. The tests decide that. Read this for the reasons behind each choice, and for the wrong versions, because you will meet them again in other people's code.

The complete solution is in `m04-bytes/lab/solution/include/nk/bytes.hpp`. All of its interesting parts appear below. The failure messages are real: each wrong version was compiled and tested, for x86-64 and for aarch64.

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

One idea is used three times. `u16` hands over its high byte and then its low byte. `u32` hands over its high *half* and its low half, and `u64` does the same again. The order is decided in one line, in `u16`. If that line is right, all three are right.

The cast `static_cast<std::uint8_t>(v)` keeps the lowest eight bits and drops the rest. That is what we want here, and the cast says so.

Every function returns `*this`, so calls can be chained. A chained message reads like its format description.

**A wrong version people write:** low byte first.

```cpp
return u8(static_cast<std::uint8_t>(v)).u8(static_cast<std::uint8_t>(v >> 8));
```

```text
  FAIL  TODO 1: u16 writes the high byte first
        … was 2c 01, expected 01 2c
```

Notice how the test finds it. It compares with bytes written by hand. A test that writes with your writer and reads with your reader would pass if both had the same mistake.

## TODO 3: raw bytes and text

```cpp
  ByteWriter& bytes(ByteView v) {
    data_.insert(data_.end(), v.begin(), v.end());
    return *this;
  }
  ByteWriter& text(std::string_view v) {
    data_.insert(data_.end(), v.begin(), v.end());
    return *this;
  }

  Bytes take() { return std::exchange(data_, Bytes{}); }   // hand over the bytes, start again empty
```

The two bodies are the same, because text is bytes. `insert` at `end()` appends a whole range. When the `char`s go into a vector of `std::uint8_t`, the character `\xC3` becomes 195 on every machine. On a PC the `char` is −61, but converting −61 to an unsigned byte gives the same pattern, `c3`.

`text` adds no length. That is deliberate. Some formats use one byte for the length and others use two, and the writer can't know which. In `report.cpp`, the caller writes the length: `.u8(size).text(name)`.

`take` was given. `std::exchange(data_, Bytes{})` puts an empty vector into `data_` and returns the old one. So the writer hands its bytes over without copying them, and starts again empty.

## TODO 4: the one bounds check

```cpp
  ByteView bytes(std::size_t n) {
    // Compare with remaining(). Writing position_ + n > size could overflow for a hostile n.
    if (n > remaining()) throw ParseError("message ends too early");
    const ByteView result = data_.subspan(position_, n);
    position_ += n;
    return result;
  }

  std::size_t remaining() const { return data_.size() - position_; }
```

These lines protect every message format in the rest of the course. Read them slowly:

1. **Compare `n` with what is left.** `remaining()` is `size − position_`. It can't go below zero, because `position_` moves only after a successful check.
2. **Throw before changing anything.** After an exception the reader is exactly as it was. The caller may try something shorter, or print the position in an error message.
3. **Return a view, not a copy.** On a Pi that handles many messages, copying each field would be wasted work. The price is that the data must stay alive as long as the view is used.

**Wrong version 1: the sum.**

```cpp
if (position_ + n > data_.size()) throw ParseError("message ends too early");
```

It looks right and passes twelve of the thirteen tests. Then:

```text
  FAIL  TODO 4: asking for too much throws ParseError and does not move the position
        test_bytes.cpp:72: expected r.bytes(std::numeric_limits<std::size_t>::max()) to throw nk::ParseError
```

The position was 1. Adding the largest `std::size_t` wraps round to 0, and 0 is not greater than 3, so the check passes. Then `position_ += n` wraps as well, and the reader is back at the start of the message. Further along in a message, other huge values of `n` pass too, and the reader hands out a view that runs far past the data.

**Wrong version 2: move first, check later.**

```cpp
const std::size_t left = remaining();
position_ += n;
if (n > left) throw ParseError("message ends too early");
```

```text
        test_bytes.cpp:69: r.position() was 4, expected 0
```

This one does throw, so it seems harmless. But now `position_` is 4 in a message of 3 bytes. The next `remaining()` calculates 3 − 4 in an unsigned type, gets a gigantic number, and every later check passes. One failed read has switched off the protection. In the same run, a cut-off `u64` was no longer refused at all.

## TODO 5: a number of any size

```cpp
  // Big-endian: the first byte is the most significant, so every further byte pushes the
  // earlier ones up by 8 bits.
  std::uint64_t number(std::size_t size) {
    std::uint64_t value = 0;
    for (const std::uint8_t b : bytes(size)) value = value << 8 | b;
    return value;
  }
```

This is the "472" method from lesson 5. Shift what you have by 8, then put the next byte into the free place. For `01 2c`, `value` is 0, then `0x01`, then `0x012c`.

`bytes(size)` does the bounds check, before the loop starts. So a cut-off number throws and the position does not move. We wrote no extra code for that.

`value << 8 | b` works without brackets, because `<<` is applied before `|`. The shift happens in 64 bits, since `value` is a `std::uint64_t`.

**A wrong version:** move every byte to its final place.

```cpp
std::size_t shift = 8 * size;
for (const std::uint8_t b : bytes(size)) value |= b << (shift -= 8);
```

```text
  FAIL  TODO 5: numbers are read big-endian
        test_bytes.cpp:84: r.u64() was 18446744073441116162, expected 17293822569102704642
```

`b` is promoted to `int`, which has 32 bits, and then shifted by up to 56. With `SAN=1`, the checker says it in plain words: `shift exponent 56 is too large for 32-bit type 'int'`. The numbers up to `u32` came out right, and that is what makes this bug last. If you prefer this style, write `std::uint64_t{b} << shift`.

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

`sign` is the sign bit of the field: `0x800` for 12 bits. `(sign << 1) - 1` is a mask of all the field's bits. For 32 bits, `sign << 1` falls out at the top and leaves 0, and 0 − 1 in an unsigned type is all ones. That happens to be the mask we need.

The last line does the "subtract if negative" rule without an `if`. With four bits, `sign` is 8:

| Pattern | Value | flip the sign bit | then subtract 8 |
|---|---|---|---|
| `0111` | 7 | 15 | 7 |
| `0000` | 0 | 8 | 0 |
| `1111` | 15 | 7 | −1 |
| `1000` | 8 | 0 | −8 |

If you wrote the rule from lesson 3 with an `if` and 64-bit arithmetic, that is equally correct, and some people find it clearer:

```cpp
const std::int64_t range = std::int64_t{1} << bits;   // 2 to the power of bits
std::int64_t result = value & (range - 1);
if (result >= range / 2) result -= range;
return static_cast<std::int32_t>(result);
```

**A wrong version:** `value &= (1u << bits) - 1;`. It works from 1 to 31. For 32 it shifts a 32-bit number by 32, which is undefined. In my runs, `sign_extend(0x7FFFFFFF, 32)` came out as 0:

```text
        test_bytes.cpp:115: nk::sign_extend(0x7FFFFFFF, 32) was 0, expected 2147483647
```

**Another one:** `static_cast<std::int16_t>(value)`. It is right for exactly one width. The first check with four bits catches it: `was 8, expected -8`.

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

- **The offset** has four nibbles. The loop takes them from the top: shifts 12, 8, 4, 0.
- **The inner loop always runs 16 times**, also when only six bytes are left. That keeps the last line aligned. A cell without a byte adds three spaces.
- **`digits[b >> 4]`** needs no cast and no stream. An `unsigned` type matters here: with a negative `char`, `b >> 4` would be negative, and so would the index.
- **The text column** grows in its own string, because it can only be printed after all the hex.

**A wrong version:** check only the lower limit, on a plain `char`.

```cpp
const char c = static_cast<char>(b);
printable += c >= 0x20 ? c : '.';
```

On a PC, `ff` becomes −1, so it turns into a dot, and only the odd byte `7f` slips through. On the Pi, `ff` stays 255, passes the test, and raw bytes go to your terminal. The test with `1f 20 7e 7f 80 c3` fails on both machines, for different reasons. It is lesson 3 in one line of code.

## The given helpers

```cpp
// Look at text as bytes. No copy, so the text must outlive the view.
inline ByteView as_bytes(std::string_view text) {
  return {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()};
}

inline std::string to_text(ByteView bytes) { return std::string(bytes.begin(), bytes.end()); }
```

`reinterpret_cast` tells the compiler to look at the same memory as another type. Lesson 4 warned about doing that with a struct. Looking at characters as `std::uint8_t` is a case the language allows: both are one byte wide, so there is no byte order, no padding and no alignment to get wrong. This is the only place in the header that does it, so your own code never has to.

## What you have, and where it goes

A finished `bytes.hpp` is a small header with a long life:

| Module | Uses it for |
|---|---|
| 05 | two bytes from the TMP102 sensor, with a 12-bit signed value: `sign_extend(…, 12)` |
| 09 | the course's own protocol: a header of 8 bytes, then the content |
| 11 | DNS messages from servers you don't control: `ParseError` earns its place |
| 17 | MQTT packets, byte by byte |
| 18 | Ethernet and IP headers from the live network |

From now on, `Bytes` means "I own this" and `ByteView` means "I am looking at this" in every header. `ParseError` always means "the data from outside is damaged". A failed system call is still a `std::system_error`, from `throw_errno` in module 02. A caller can tell the two apart and react differently: ignore a damaged message, but repair or restart a broken connection.

Keep your sheet of paper. In module 05 the two bytes come from a real sensor on your breadboard, and decoding them by hand is again the first step.
