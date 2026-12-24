#include "nk/bytes.hpp"
#include "nktest.hpp"

using nk::Bytes;

TEST_CASE("writer is big-endian and chainable") {
  nk::ByteWriter w;
  w.u8(0x01).u16(0x0203).u32(0x04050607).u64(0x08090A0B0C0D0E0Full).text("hi").bytes(Bytes{0xFF});
  CHECK(w.view().size() == w.size());
  CHECK(w.take() == (Bytes{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 'h', 'i', 0xFF}));
  CHECK_EQ(w.size(), 0u);
}

TEST_CASE("reader returns what the writer wrote") {
  const Bytes data = nk::ByteWriter().u8(0xFE).u16(0xFFFE).u32(0xFFFFFFFE).u64(~0ull - 1).text("abc").take();
  nk::ByteReader r(data);
  CHECK_EQ(int{r.u8()}, 0xFE);
  CHECK_EQ(r.u16(), 0xFFFE);
  CHECK_EQ(r.u32(), 0xFFFFFFFEu);
  CHECK_EQ(r.u64(), ~0ull - 1);
  CHECK_EQ(r.position(), 15u);
  CHECK_EQ(r.remaining(), 3u);
  CHECK_EQ(nk::to_text(r.bytes(3)), "abc");
  CHECK_EQ(r.bytes(0).size(), 0u);
}

TEST_CASE("reading past the end throws and does not move the position") {
  const Bytes data{1, 2, 3};
  nk::ByteReader r(data);
  CHECK_THROWS(r.u32(), nk::ParseError);
  CHECK_THROWS(r.bytes(static_cast<std::size_t>(-1)), nk::ParseError);
  CHECK_EQ(r.position(), 0u);
  CHECK_EQ(r.u16(), 0x0102);
  CHECK_THROWS(r.u16(), nk::ParseError);
  CHECK_THROWS(nk::ByteReader(nk::ByteView{}).u8(), nk::ParseError);
}

TEST_CASE("text and bytes convert without sign trouble") {
  const std::string text = "\xC3\xA9\x01";
  CHECK_EQ(int{nk::as_bytes(text)[0]}, 0xC3);
  CHECK_EQ(nk::to_text(nk::as_bytes(text)), text);
}

TEST_CASE("sign_extend") {
  CHECK_EQ(nk::sign_extend(0x7FF, 12), 2047);
  CHECK_EQ(nk::sign_extend(0x800, 12), -2048);
  CHECK_EQ(nk::sign_extend(0xFFF, 12), -1);
  CHECK_EQ(nk::sign_extend(0xF001, 12), 1);
  CHECK_EQ(nk::sign_extend(1, 1), -1);
  CHECK_EQ(nk::sign_extend(0xFFFFFFFF, 32), -1);
  CHECK_EQ(nk::sign_extend(0x7FFFFFFF, 32), 2147483647);
  CHECK_THROWS(nk::sign_extend(1, 0), std::invalid_argument);
  CHECK_THROWS(nk::sign_extend(1, 33), std::invalid_argument);
}

TEST_CASE("hexdump layout") {
  CHECK_EQ(nk::hexdump({}), "");
  CHECK_EQ(nk::hexdump(Bytes{0x4E, 0x4B, 0x01, 0x03, 0, 0, 0, 0xFF, 'h', 'i'}),
           "0000  4e 4b 01 03 00 00 00 ff  68 69                    |NK......hi|\n");
  const std::string two = nk::hexdump(Bytes(17, 'A'));
  CHECK_EQ(two.substr(two.find('\n') + 1, 8), "0010  41");
}

TEST_MAIN()
