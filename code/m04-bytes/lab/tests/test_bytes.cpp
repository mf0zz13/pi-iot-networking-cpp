#include <nktest.hpp>

#include <cstddef>
#include <string>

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

// Compares a dump with the expected one and shows both, one below the other.
// Everything that is not printable is spelled out, so that no raw byte reaches the terminal.
static std::string visible(const std::string& text) {
  std::string out;
  for (const char c : text) {
    const auto b = static_cast<std::uint8_t>(c);
    if (c == '\n') out += "\\n";
    else if (b < 0x20 || b > 0x7E) out += "\\x" + hex(Bytes{b});
    else out += c;
  }
  return out;
}
static void check_dump(ByteView data, const std::string& expected) {
  const std::string actual = nk::hexdump(data);
  if (actual == expected) return;
  std::size_t same = 0;
  while (same < actual.size() && same < expected.size() && actual[same] == expected[same]) ++same;
  throw nktest::Failure{"hexdump of " + std::to_string(data.size()) +
                        " byte(s): the ^ marks the first difference (\\n is the newline)\n"
                        "        yours    " + visible(actual) + "\n"
                        "        expected " + visible(expected) + "\n"
                        "                 " + std::string(visible(expected.substr(0, same)).size(), ' ') + "^"};
}

// Asks for n bytes that are really there.
static std::string take(ByteReader& r, std::size_t n) {
  const std::size_t left = r.remaining();
  try {
    return hex(r.bytes(n));
  } catch (const nk::ParseError&) {
    throw nktest::Failure{"bytes(" + std::to_string(n) + ") was refused, but " + std::to_string(left) +
                          " byte(s) were left"};
  }
}

// Runs a call that must be refused with exactly this type of exception.
template <class Expected, class Call>
static void must_throw(const std::string& what, const std::string& type, Call call) {
  try {
    call();
  } catch (const Expected&) {
    return;
  } catch (const std::exception& e) {
    if (std::string(e.what()).starts_with("TODO")) throw;   // not written yet
    throw nktest::Failure{what + " threw another type of exception, with the text '" + e.what() +
                          "'. Expected: " + type};
  }
  throw nktest::Failure{what + " was accepted. Expected: " + type};
}
static void must_refuse(ByteReader& r, std::size_t n) {
  const std::size_t before = r.position();
  const std::string what = "bytes(" + std::to_string(n) + ") at position " + std::to_string(before) +
                           ", with " + std::to_string(r.remaining()) + " byte(s) left,";
  must_throw<nk::ParseError>(what, "nk::ParseError", [&] { r.bytes(n); });
  if (r.position() != before) {
    throw nktest::Failure{what + " threw, but moved the position to " + std::to_string(r.position())};
  }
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
  CHECK_EQ(hex(ByteWriter().u8(1).bytes(Bytes{2, 3}).text("A").bytes(Bytes{4}).view()), "01 02 03 41 04");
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
  CHECK_EQ(take(r, 2), "0a 0b");
  CHECK_EQ(r.position(), 2u);
  CHECK_EQ(r.remaining(), 3u);
  CHECK_EQ(take(r, 0), "");
  CHECK_EQ(take(r, 3), "0c 0d 0e");   // exactly up to the end
  CHECK_EQ(r.remaining(), 0u);
  CHECK_EQ(take(r, 0), "");   // asking for nothing at the end is fine
}

TEST_CASE("TODO 4: asking for too much throws ParseError and does not move the position") {
  const Bytes data{1, 2, 3};
  ByteReader r(data);
  must_refuse(r, 4);
  CHECK_EQ(take(r, 1), "01");
  // The largest number a size_t can hold: position + n starts again at 0.
  must_refuse(r, static_cast<std::size_t>(-1));
  CHECK_EQ(take(r, 2), "02 03");
  must_refuse(r, 1);
  ByteReader empty{ByteView{}};
  must_refuse(empty, 1);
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
  must_throw<nk::ParseError>("u32() with 3 bytes left", "nk::ParseError", [&] { r.u32(); });
  CHECK_EQ(r.position(), 0u);
  must_throw<nk::ParseError>("u64() with 3 bytes left", "nk::ParseError", [&] { r.u64(); });
  CHECK_EQ(r.position(), 0u);
  CHECK_EQ(int{r.u16()}, 300);
  must_throw<nk::ParseError>("u16() with 1 byte left", "nk::ParseError", [&] { r.u16(); });
  CHECK_EQ(int{r.u8()}, 7);
  must_throw<nk::ParseError>("u8() at the end", "nk::ParseError", [&] { r.u8(); });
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
  for (const unsigned bits : {0u, 33u}) {
    must_throw<std::invalid_argument>("sign_extend(1, " + std::to_string(bits) + ")", "std::invalid_argument",
                                      [&] { nk::sign_extend(1, bits); });
  }
}

TEST_CASE("TODO 7: hexdump of nothing, and of one short line") {
  check_dump({}, "");
  const Bytes data{0x07, 0x01, 0x2C, 0x8D, 0xFF, 0x38, 0x05, 'p', 'o', 'r', 'c', 'h'};
  check_dump(data, "0000  07 01 2c 8d ff 38 05 70  6f 72 63 68              |..,..8.porch|\n");
}

TEST_CASE("TODO 7: hexdump shows a byte as text only if it is 0x20 to 0x7E") {
  check_dump(Bytes{0x1F, 0x20, 0x7E, 0x7F, 0x80, 0xFF},
             "0000  1f 20 7e 7f 80 ff                                 |. ~...|\n");
}

TEST_CASE("TODO 7: hexdump starts a new line every 16 bytes") {
  const std::string full = "41 41 41 41 41 41 41 41  41 41 41 41 41 41 41 41  |AAAAAAAAAAAAAAAA|\n";
  check_dump(Bytes(16, 'A'), "0000  " + full);
  check_dump(Bytes(17, 'A'), "0000  " + full +
                                 "0010  41                                                |A|\n");
  // 300 bytes are 19 lines. The last one starts at byte 288, which is 0120 in hex.
  const std::string long_dump = nk::hexdump(Bytes(300, 'A'));
  const std::string last_line = long_dump.substr(long_dump.rfind('\n', long_dump.size() - 2) + 1);
  CHECK_EQ(last_line.substr(0, 11), "0120  41 41");
}

TEST_MAIN()
