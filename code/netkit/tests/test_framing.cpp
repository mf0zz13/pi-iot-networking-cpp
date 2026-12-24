#include "nk/framing.hpp"
#include "nktest.hpp"

using nk::Bytes;
using nk::Frame;
using nk::MsgType;

static nk::FrameDecoder decoder_with(const Bytes& data) {
  nk::FrameDecoder decoder;
  decoder.feed(data);
  return decoder;
}

TEST_CASE("the bytes on the wire") {
  CHECK(nk::encode_frame({MsgType::Command, {'h', 'i'}}) == (Bytes{0x4E, 0x4B, 1, 4, 0, 0, 0, 2, 'h', 'i'}));
  CHECK_THROWS(nk::encode_frame({MsgType::Ack, Bytes(65537)}), std::length_error);
}

TEST_CASE("frames survive arriving one byte at a time") {
  Bytes stream = nk::encode_frame({MsgType::Hello, {1, 2, 3}});
  const Bytes second = nk::encode_frame({MsgType::Ping, {}});
  stream.insert(stream.end(), second.begin(), second.end());
  nk::FrameDecoder decoder;
  std::vector<Frame> frames;
  for (const std::uint8_t byte : stream) {
    decoder.feed(nk::ByteView(&byte, 1));
    while (auto frame = decoder.next()) frames.push_back(*frame);
  }
  CHECK_EQ(frames.size(), 2u);
  CHECK(frames[0].type == MsgType::Hello);
  CHECK(frames[0].payload == (Bytes{1, 2, 3}));
  CHECK(frames[1].type == MsgType::Ping);
  CHECK(frames[1].payload.empty());
}

TEST_CASE("many frames in one feed, plus the start of another") {
  Bytes stream;
  for (int i = 0; i < 1000; ++i) {
    const Bytes one = nk::encode_frame({MsgType::Telemetry, Bytes(static_cast<std::size_t>(i % 7), 9)});
    stream.insert(stream.end(), one.begin(), one.end());
  }
  stream.push_back(0x4E);
  nk::FrameDecoder decoder = decoder_with(stream);
  int count = 0;
  while (decoder.next()) ++count;
  CHECK_EQ(count, 1000);
  const Bytes rest = nk::encode_frame({MsgType::Error, {5}});
  decoder.feed(nk::ByteView(rest).subspan(1));
  CHECK(decoder.next()->type == MsgType::Error);
}

TEST_CASE("the largest payload is accepted, one more is not") {
  const Bytes big(nk::snp_max_payload, 7);
  CHECK(decoder_with(nk::encode_frame({MsgType::Telemetry, big})).next()->payload == big);
  CHECK_THROWS(decoder_with({0x4E, 0x4B, 1, 3, 0, 1, 0, 1}).next(), nk::ParseError);
}

TEST_CASE("bad headers are refused before the payload arrives, every time") {
  CHECK_THROWS(decoder_with({0x4E, 0x4C, 1, 1, 0, 0, 0, 0}).next(), nk::ParseError);
  CHECK_THROWS(decoder_with({0x4E, 0x4B, 2, 1, 0, 0, 0, 0}).next(), nk::ParseError);
  CHECK_THROWS(decoder_with({0x4E, 0x4B, 1, 0, 0, 0, 0, 0}).next(), nk::ParseError);
  CHECK_THROWS(decoder_with({0x4E, 0x4B, 1, 8, 0, 0, 0, 0}).next(), nk::ParseError);
  nk::FrameDecoder huge = decoder_with({0x4E, 0x4B, 1, 1, 0xFF, 0xFF, 0xFF, 0xFF});
  CHECK_THROWS(huge.next(), nk::ParseError);
  CHECK_THROWS(huge.next(), nk::ParseError);
}

TEST_CASE("lines with both kinds of ending") {
  nk::LineDecoder decoder;
  decoder.feed(nk::as_bytes("one\r\ntwo\n\nthr"));
  CHECK(*decoder.next() == "one");
  CHECK(*decoder.next() == "two");
  CHECK(*decoder.next() == "");
  CHECK(!decoder.next());
  decoder.feed(nk::as_bytes("ee\r"));
  CHECK(!decoder.next());
  decoder.feed(nk::as_bytes("\n"));
  CHECK(*decoder.next() == "three");
}

TEST_CASE("line length limit") {
  nk::LineDecoder exact(4);
  exact.feed(nk::as_bytes("abcd\r"));
  CHECK(!exact.next());
  exact.feed(nk::as_bytes("\n"));
  CHECK(*exact.next() == "abcd");
  nk::LineDecoder endless(4);
  endless.feed(nk::as_bytes("abcde"));
  CHECK_THROWS(endless.next(), nk::ParseError);
  nk::LineDecoder finished(4);
  finished.feed(nk::as_bytes("abcde\n"));
  CHECK_THROWS(finished.next(), nk::ParseError);
}

TEST_MAIN()
