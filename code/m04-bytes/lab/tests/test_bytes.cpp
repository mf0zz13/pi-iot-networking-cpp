#include <nktest.hpp>

#include <limits>

#include "nk/bytes.hpp"

using nk::ByteReader;
using nk::Bytes;
using nk::ByteView;
using nk::ByteWriter;

// Shows bytes as "01 2c ff", so that a failed check prints something you can read.
// It does not use nk::hexdump, because that may be the part that is not finished yet.
static std::string hex(ByteView data) {
  const char* const digits = "0123456789abcdef";
  std::string out;
  for (const std::uint8_t b : data) {
    if (!out.empty()) out += ' ';
    out += digits[b / 16];
    out += digits[b % 16];
  }
  return out;
}

TEST_CASE("TODO 1: u16 writes the high byte first") {
  CHECK_EQ(hex(ByteWriter().u16(0x012C).view()), "01 2c");
  CHECK_EQ(hex(ByteWriter().u16(0xFF38).view()), "ff 38");
  CHECK_EQ(hex(ByteWriter().u16(5).view()), "00 05");
}

TEST_CASE("TODO 2: u32 and u64 write the most significant byte first") {
  CHECK_EQ(hex(ByteWriter().u32(0x0A0B0C0D).view()), "0a 0b 0c 0d");
  CHECK_EQ(hex(ByteWriter().u32(0x80000001).view()), "80 00 00 01");
  CHECK_EQ(hex(ByteWriter().u64(0x0102030405060708).view()), "01 02 03 04 05 06 07 08");
  CHECK_EQ(hex(ByteWriter().u64(0xF000000000000001).view()), "f0 00 00 00 00 00 00 01");
}

TEST_CASE("TODO 3: bytes and text append exactly what they are given") {
  CHECK_EQ(hex(ByteWriter().bytes(Bytes{0x00, 0xFF, 0x7F}).view()), "00 ff 7f");
  CHECK_EQ(hex(ByteWriter().text("hi").view()), "68 69");
  CHECK_EQ(hex(ByteWriter().text("\xC3\xA9").view()), "c3 a9");
  CHECK_EQ(hex(ByteWriter().bytes({}).text("").view()), "");
}

TEST_CASE("TODOs 1-3: calls can be chained, and take() empties the writer") {
  ByteWriter w;
  w.u8(0x07).u16(0x012C).u8(0x8D).u16(0xFF38).u8(5).text("porch");
  CHECK_EQ(w.size(), 12u);
  CHECK_EQ(hex(w.take()), "07 01 2c 8d ff 38 05 70 6f 72 63 68");
  CHECK_EQ(w.size(), 0u);
}

TEST_CASE("TODO 4: bytes(n) returns the next n bytes and moves on") {
  const Bytes data{10, 11, 12, 13, 14};
  ByteReader r(data);
  CHECK_EQ(hex(r.bytes(2)), "0a 0b");
  CHECK_EQ(r.position(), 2u);
  CHECK_EQ(r.remaining(), 3u);
  CHECK_EQ(r.bytes(0).size(), 0u);
  CHECK_EQ(hex(r.bytes(3)), "0c 0d 0e");
  CHECK_EQ(r.remaining(), 0u);
  CHECK_EQ(r.bytes(0).size(), 0u);   // asking for nothing at the end is fine
}

TEST_CASE("TODO 4: asking for too much throws ParseError and does not move the position") {
  const Bytes data{1, 2, 3};
  ByteReader r(data);
  CHECK_THROWS(r.bytes(4), nk::ParseError);
  CHECK_EQ(r.position(), 0u);
  CHECK_EQ(hex(r.bytes(1)), "01");
  // The largest possible n: position + n wraps round to 0, so do not compare the sum.
  CHECK_THROWS(r.bytes(std::numeric_limits<std::size_t>::max()), nk::ParseError);
  CHECK_EQ(r.position(), 1u);
  CHECK_EQ(hex(r.bytes(2)), "02 03");
  CHECK_THROWS(ByteReader(ByteView{}).bytes(1), nk::ParseError);
}

TEST_CASE("TODO 5: numbers are read big-endian") {
  const Bytes data{0xFE, 0x01, 0x2C, 0x80, 0, 0, 1, 0xF0, 0, 0, 0, 0, 0, 0, 2};
  ByteReader r(data);
  CHECK_EQ(int{r.u8()}, 0xFE);
  CHECK_EQ(int{r.u16()}, 300);
  CHECK_EQ(r.u32(), 0x80000001u);
  CHECK_EQ(r.u64(), 0xF000000000000002u);
  CHECK_EQ(r.remaining(), 0u);
}

TEST_CASE("TODOs 4-5: a number that is cut off throws and does not move the position") {
  const Bytes data{0x01, 0x2C, 0x07};
  ByteReader r(data);
  CHECK_THROWS(r.u32(), nk::ParseError);
  CHECK_THROWS(r.u64(), nk::ParseError);
  CHECK_EQ(r.position(), 0u);
  CHECK_EQ(int{r.u16()}, 300);
  CHECK_THROWS(r.u16(), nk::ParseError);
  CHECK_EQ(int{r.u8()}, 7);
  CHECK_THROWS(r.u8(), nk::ParseError);
}

TEST_CASE("TODO 6: sign_extend reads the lowest bits as two's complement") {
  CHECK_EQ(nk::sign_extend(0x7, 4), 7);
  CHECK_EQ(nk::sign_extend(0x8, 4), -8);
  CHECK_EQ(nk::sign_extend(0xE, 4), -2);
  CHECK_EQ(nk::sign_extend(0x7FF, 12), 2047);
  CHECK_EQ(nk::sign_extend(0x800, 12), -2048);
  CHECK_EQ(nk::sign_extend(0xFFF, 12), -1);
  CHECK_EQ(nk::sign_extend(0xFF38, 16), -200);
}

TEST_CASE("TODO 6: sign_extend ignores higher bits, and handles widths 1 and 32") {
  CHECK_EQ(nk::sign_extend(0xF001, 12), 1);
  CHECK_EQ(nk::sign_extend(0x7FFF, 12), -1);
  CHECK_EQ(nk::sign_extend(1, 1), -1);
  CHECK_EQ(nk::sign_extend(0, 1), 0);
  CHECK_EQ(nk::sign_extend(0x7FFFFFFF, 32), 2147483647);
  CHECK_EQ(nk::sign_extend(0xFFFFFFFF, 32), -1);
  CHECK_THROWS(nk::sign_extend(1, 0), std::invalid_argument);
  CHECK_THROWS(nk::sign_extend(1, 33), std::invalid_argument);
}

TEST_CASE("TODO 7: hexdump of nothing, and of one short line") {
  CHECK_EQ(nk::hexdump({}), "");
  const Bytes data{0x07, 0x01, 0x2C, 0x8D, 0xFF, 0x38, 0x05, 'p', 'o', 'r', 'c', 'h'};
  CHECK_EQ(nk::hexdump(data),
           "0000  07 01 2c 8d ff 38 05 70  6f 72 63 68              |..,..8.porch|\n");
}

TEST_CASE("TODO 7: hexdump shows a byte as text only if it is 0x20 to 0x7E") {
  CHECK_EQ(nk::hexdump(Bytes{0x1F, 0x20, 0x7E, 0x7F, 0x80, 0xC3}),
           "0000  1f 20 7e 7f 80 c3                                 |. ~...|\n");
}

TEST_CASE("TODO 7: hexdump starts a new line every 16 bytes") {
  CHECK_EQ(nk::hexdump(Bytes(16, 'A')),
           "0000  41 41 41 41 41 41 41 41  41 41 41 41 41 41 41 41  |AAAAAAAAAAAAAAAA|\n");
  const std::string long_dump = nk::hexdump(Bytes(300, 'A'));   // 19 lines
  CHECK_EQ(long_dump.size() > 0 ? long_dump.substr(long_dump.rfind('\n', long_dump.size() - 2) + 1, 11) : "",
           "0120  41 41");
}

TEST_MAIN()
