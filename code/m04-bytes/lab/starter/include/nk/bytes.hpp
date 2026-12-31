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
    // TODO 1: append the high byte, then the low byte. u8() does the appending.
    (void)v;   // only silences "unused parameter"; delete it when you use v
    throw std::logic_error("TODO 1: ByteWriter::u16");
  }
  ByteWriter& u32(std::uint32_t v) {
    // TODO 2: append four bytes, most significant first. Can u16() do half of the work?
    (void)v;
    throw std::logic_error("TODO 2: ByteWriter::u32");
  }
  ByteWriter& u64(std::uint64_t v) {
    // TODO 2, continued: append eight bytes, most significant first.
    (void)v;
    throw std::logic_error("TODO 2: ByteWriter::u64");
  }
  // v must not look at this writer's own bytes: they may move while the vector grows. Copy them first.
  ByteWriter& bytes(ByteView v) {
    // TODO 3: append every byte of v, in order.
    (void)v;
    throw std::logic_error("TODO 3: ByteWriter::bytes");
  }
  ByteWriter& text(std::string_view v) {   // the same rule as for bytes()
    // TODO 3, continued: append every byte of v. No length in front, no zero at the end.
    (void)v;
    throw std::logic_error("TODO 3: ByteWriter::text");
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
    // TODO 4: if fewer than n bytes remain, throw ParseError and leave position_ alone.
    // Otherwise return a view of the next n bytes and move position_ past them.
    // n may be any number at all, even the largest size_t.
    (void)n;
    throw std::logic_error("TODO 4: ByteReader::bytes");
  }

  std::size_t remaining() const { return data_.size() - position_; }
  std::size_t position() const { return position_; }

 private:
  // Big-endian: the first byte is the most significant, so every further byte pushes the
  // earlier ones up by 8 bits.
  std::uint64_t number(std::size_t size) {
    // TODO 5: take `size` bytes (1, 2, 4 or 8) with bytes() and combine them into one value.
    (void)size;
    throw std::logic_error("TODO 5: ByteReader::number");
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
  // TODO 6: throw std::invalid_argument unless bits is 1..32. Ignore everything above the
  // lowest `bits` bits of value. Must work for every width, 32 included.
  (void)value;
  (void)bits;
  throw std::logic_error("TODO 6: sign_extend");
}

// Sixteen bytes per line: offset, hex, then the printable characters.
//   0000  4e 4b 01 03 00 00 00 02  68 69                    |NK......hi|
inline std::string hexdump(ByteView data) {
  // TODO 7: one line per 16 bytes. No data gives an empty string. Each line is
  //   offset (4 hex digits), two spaces,
  //   16 cells of three characters: two hex digits and a space, or three spaces if there is
  //   no byte here; one extra space before cell 8,
  //   one space, then '|', the printable characters (0x20..0x7E, others as '.'), '|', newline.
  (void)data;
  throw std::logic_error("TODO 7: hexdump");
}

}  // namespace nk
