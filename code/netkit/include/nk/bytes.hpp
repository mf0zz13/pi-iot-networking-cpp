// M04 — reading and writing binary data safely, always big-endian ("network byte order").
#pragma once
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace nk {

using Bytes = std::vector<std::uint8_t>;          // owns its bytes
using ByteView = std::span<const std::uint8_t>;   // only looks at bytes that somebody else owns

// Thrown when data from outside (a socket, a sensor, a file) is not what it should be.
struct ParseError : std::runtime_error {
  using std::runtime_error::runtime_error;
};

// Builds a message one field at a time. Shifting works on values, not on memory, so the
// result is the same on every CPU, whatever its own byte order is.
class ByteWriter {
 public:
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

 private:
  Bytes data_;
};

// Reads a message one field at a time. Every read is bounds-checked in ONE place (bytes()),
// so a message that lies about its length causes a ParseError, never an out-of-bounds read.
class ByteReader {
 public:
  explicit ByteReader(ByteView data) : data_(data) {}      // does not copy: keep the data alive

  std::uint8_t u8() { return static_cast<std::uint8_t>(number(1)); }
  std::uint16_t u16() { return static_cast<std::uint16_t>(number(2)); }
  std::uint32_t u32() { return static_cast<std::uint32_t>(number(4)); }
  std::uint64_t u64() { return number(8); }

  ByteView bytes(std::size_t n) {
    // Compare with remaining(). Writing position_ + n > size could overflow for a hostile n.
    if (n > remaining()) throw ParseError("message ends too early");
    const ByteView result = data_.subspan(position_, n);
    position_ += n;
    return result;
  }

  std::size_t remaining() const { return data_.size() - position_; }
  std::size_t position() const { return position_; }

 private:
  // Big-endian: the first byte is the most significant, so every further byte pushes the
  // earlier ones up by 8 bits.
  std::uint64_t number(std::size_t size) {
    std::uint64_t value = 0;
    for (const std::uint8_t b : bytes(size)) value = value << 8 | b;
    return value;
  }

  ByteView data_;
  std::size_t position_ = 0;
};

// Look at text as bytes. No copy, so the text must outlive the view.
inline ByteView as_bytes(std::string_view text) {
  return {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()};
}

inline std::string to_text(ByteView bytes) { return std::string(bytes.begin(), bytes.end()); }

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

}  // namespace nk
