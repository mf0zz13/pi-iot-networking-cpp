// Tests for nk/framing.hpp: feeds the decoders one byte at a time, many frames at once, and
// headers that lie.
#include <malloc.h>

#include <algorithm>
#include <cstdint>
#include <nktest.hpp>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

#include "nk/framing.hpp"

using nk::Bytes;
using nk::ByteView;
using nk::Frame;
using nk::MsgType;

// ---- helpers ---------------------------------------------------------------------------------

static void expect(bool ok, const std::string& hint) {
  if (!ok) throw nktest::Failure{hint};
}

static Bytes join(const std::vector<Frame>& frames) {
  Bytes stream;
  for (const Frame& frame : frames) {
    const Bytes one = nk::encode_frame(frame);
    stream.insert(stream.end(), one.begin(), one.end());
  }
  return stream;
}

static std::string describe(const Frame& frame) {
  return "type " + std::to_string(static_cast<int>(frame.type)) + ", " +
         std::to_string(frame.payload.size()) + " bytes of payload";
}

// Calls next() until it returns nullopt. Stops after `limit` messages, so that a decoder which
// returns the same message for ever fails here instead of filling the Pi's memory.
template <class Decoder>
static auto drain(Decoder& decoder, std::size_t limit) {
  std::vector<typename decltype(decoder.next())::value_type> messages;
  while (auto message = decoder.next()) {
    messages.push_back(std::move(*message));
    expect(messages.size() <= limit,
           "next() returned more messages than were sent. Does it advance consumed_ past each one, "
           "and does feed() reset consumed_ after erasing?");
  }
  return messages;
}

static void expect_frames(const std::vector<Frame>& got, const std::vector<Frame>& sent,
                          const std::string& how) {
  expect(got.size() == sent.size(), how + ": sent " + std::to_string(sent.size()) + " frames, got " +
                                        std::to_string(got.size()));
  for (std::size_t i = 0; i < sent.size(); ++i) {
    expect(got[i].type == sent[i].type && got[i].payload == sent[i].payload,
           how + ": frame " + std::to_string(i) + " should be " + describe(sent[i]) + ", got " +
               describe(got[i]) + (got[i].payload.size() == sent[i].payload.size()
                                       ? " (the type or the payload bytes differ)" : ""));
  }
}

// Feeds one complete or incomplete header and expects next() to refuse it, twice.
static void expect_refused(const Bytes& data, const std::string& what) {
  nk::FrameDecoder decoder;
  decoder.feed(data);   // must not throw: only next() judges
  for (const char* round : {"the first", "the second"}) {
    try {
      const auto frame = decoder.next();
      expect(false, what + ": " + round + " call of next() " +
                        (frame ? "returned a frame" : "returned nullopt (it waits for more data)") +
                        ", expected ParseError");
    } catch (const nk::ParseError&) {
    }
  }
}

static const std::vector<Frame> kConversation{
    {MsgType::Hello, {'h', 'u', 'b'}},
    {MsgType::Ping, {}},                               // no payload at all
    {MsgType::Command, {'N', 'K', 1, 3, 0, 0, 0, 9}},   // a payload that looks like a header
    {MsgType::Telemetry, Bytes(300, 0xFF)},            // the length needs two bytes
    {MsgType::Error, {0}},
};

// ---- encode_frame ----------------------------------------------------------------------------

TEST_CASE("encode: the exact bytes on the wire") {
  CHECK_EQ(nk::hexdump(nk::encode_frame({MsgType::Command, {'h', 'i'}})),
           nk::hexdump(Bytes{0x4E, 0x4B, 1, 4, 0, 0, 0, 2, 'h', 'i'}));
  CHECK_EQ(nk::hexdump(nk::encode_frame({MsgType::Ping, {}})),
           nk::hexdump(Bytes{0x4E, 0x4B, 1, 5, 0, 0, 0, 0}));
}

TEST_CASE("encode: 65536 bytes of payload are allowed, 65537 are a length_error") {
  CHECK_EQ(nk::encode_frame({MsgType::Telemetry, Bytes(65536)}).size(), std::size_t{65544});
  CHECK_THROWS(nk::encode_frame({MsgType::Telemetry, Bytes(65537)}), std::length_error);
}

// ---- FrameDecoder ----------------------------------------------------------------------------

TEST_CASE("frames: nothing in, nothing out") {
  nk::FrameDecoder decoder;
  expect(!decoder.next(), "next() before any feed() must return nullopt");
  decoder.feed({});
  expect(!decoder.next(), "next() after an empty feed() must return nullopt");
}

TEST_CASE("frames: one whole frame, then nullopt") {
  nk::FrameDecoder decoder;
  decoder.feed(join({kConversation[0]}));
  expect_frames(drain(decoder, 1), {kConversation[0]}, "one feed");
}

TEST_CASE("frames: one byte at a time, and never too early") {
  const Bytes stream = nk::encode_frame({MsgType::Hello, {1, 2, 3}});
  nk::FrameDecoder decoder;
  for (std::size_t i = 0; i < stream.size(); ++i) {
    decoder.feed(ByteView(&stream[i], 1));
    const auto frame = decoder.next();
    const bool last = i + 1 == stream.size();
    expect(frame.has_value() == last,
           "after byte " + std::to_string(i + 1) + " of " + std::to_string(stream.size()) +
               " next() returned " + (frame ? "a frame" : "nullopt") + ", expected " +
               (last ? "the frame" : "nullopt"));
    if (last) expect_frames({*frame}, {{MsgType::Hello, {1, 2, 3}}}, "one byte at a time");
  }
}

TEST_CASE("frames: a whole conversation, one byte at a time") {
  nk::FrameDecoder decoder;
  std::vector<Frame> got;
  for (const std::uint8_t byte : join(kConversation)) {
    decoder.feed(ByteView(&byte, 1));
    for (Frame& frame : drain(decoder, 1)) got.push_back(std::move(frame));
  }
  expect_frames(got, kConversation, "one byte at a time");
}

TEST_CASE("frames: cut in two at every possible place") {
  const Bytes stream = join(kConversation);
  for (std::size_t cut = 0; cut <= stream.size(); ++cut) {
    nk::FrameDecoder decoder;
    std::vector<Frame> got;
    for (const ByteView part : {ByteView(stream).first(cut), ByteView(stream).subspan(cut)}) {
      decoder.feed(part);
      for (Frame& frame : drain(decoder, kConversation.size())) got.push_back(std::move(frame));
    }
    expect_frames(got, kConversation, "cut after byte " + std::to_string(cut));
  }
}

TEST_CASE("frames: 1000 at once, plus the first byte of another") {
  std::vector<Frame> sent;
  for (int i = 0; i < 1000; ++i) {
    sent.push_back({MsgType::Telemetry, Bytes(static_cast<std::size_t>(i % 7), static_cast<std::uint8_t>(i))});
  }
  Bytes stream = join(sent);
  stream.push_back(0x4E);
  nk::FrameDecoder decoder;
  decoder.feed(stream);
  expect_frames(drain(decoder, 1000), sent, "1000 frames in one feed");

  const Bytes last = nk::encode_frame({MsgType::Pong, {5}});
  decoder.feed(ByteView(last).subspan(1));
  expect_frames(drain(decoder, 1), {{MsgType::Pong, {5}}}, "the rest of the last frame");
}

TEST_CASE("frames: pieces of random size") {
  std::mt19937 random(9);   // a fixed seed: the same pieces every time
  std::vector<Frame> sent;
  for (int i = 0; i < 200; ++i) {
    sent.push_back({static_cast<MsgType>(1 + i % 7), Bytes(random() % 500, static_cast<std::uint8_t>(i))});
  }
  const Bytes stream = join(sent);
  nk::FrameDecoder decoder;
  std::vector<Frame> got;
  for (std::size_t at = 0; at < stream.size();) {
    const std::size_t size = std::min<std::size_t>(1 + random() % 1500, stream.size() - at);
    decoder.feed(ByteView(stream).subspan(at, size));
    at += size;
    for (Frame& frame : drain(decoder, sent.size())) got.push_back(std::move(frame));
  }
  expect_frames(got, sent, "random pieces");
}

TEST_CASE("frames: two feeds before the first next()") {
  const Bytes stream = join(kConversation);
  nk::FrameDecoder decoder;
  decoder.feed(ByteView(stream).first(20));
  decoder.feed(ByteView(stream).subspan(20));
  expect_frames(drain(decoder, kConversation.size()), kConversation, "feed, feed, next");
}

// How much memory the program has asked for and not given back, in bytes.
static std::size_t memory_held() { return ::mallinfo2().uordblks + ::mallinfo2().hblkhd; }

static void expect_little_memory(std::size_t before, std::size_t fed) {
  const std::size_t now = memory_held();
  const std::size_t held = now > before ? now - before : 0;
  expect(held < 1'000'000, "after " + std::to_string(fed / 1000) + " KB of finished messages, the decoder still holds " +
                               std::to_string(held / 1000) + " KB. feed() must erase what next() has handed out");
}

TEST_CASE("frames: what was handed out does not stay in memory") {
  const Bytes one = nk::encode_frame({MsgType::Telemetry, Bytes(1000, 1)});
  nk::FrameDecoder decoder;
  const std::size_t before = memory_held();
  for (int i = 0; i < 5000; ++i) {
    decoder.feed(one);
    drain(decoder, 1);
  }
  expect_little_memory(before, 5000 * one.size());
}

TEST_CASE("frames: the largest payload arrives complete") {
  const std::vector<Frame> sent{{MsgType::Telemetry, Bytes(65536, 7)}, {MsgType::Ping, {}}};
  nk::FrameDecoder decoder;
  decoder.feed(join(sent));
  expect_frames(drain(decoder, 2), sent, "65536 bytes of payload");
}

// ---- hostile input ---------------------------------------------------------------------------

TEST_CASE("hostile: wrong magic, version or type") {
  expect_refused({0x4E, 0x4C, 1, 1, 0, 0, 0, 0}, "magic 4e 4c");
  expect_refused({0x4B, 0x4E, 1, 1, 0, 0, 0, 0}, "magic with its bytes swapped");
  expect_refused({0x4E, 0x4B, 0, 1, 0, 0, 0, 0}, "version 0");
  expect_refused({0x4E, 0x4B, 2, 1, 0, 0, 0, 0}, "version 2");
  expect_refused({0x4E, 0x4B, 1, 0, 0, 0, 0, 0}, "type 0");
  expect_refused({0x4E, 0x4B, 1, 8, 0, 0, 0, 0}, "type 8");
  expect_refused({0x4E, 0x4B, 1, 255, 0, 0, 0, 0}, "type 255");
}

TEST_CASE("hostile: lengths over the limit, refused from the header alone") {
  expect_refused({0x4E, 0x4B, 1, 3, 0x00, 0x01, 0x00, 0x01}, "length 65537");
  expect_refused({0x4E, 0x4B, 1, 3, 0x01, 0x00, 0x00, 0x00}, "length 16777216");
  expect_refused({0x4E, 0x4B, 1, 3, 0x80, 0x00, 0x00, 0x00}, "length 2147483648");
  expect_refused({0x4E, 0x4B, 1, 3, 0xFF, 0xFF, 0xFF, 0xFF}, "length 4294967295");
}

TEST_CASE("hostile: a bad type is refused although its payload is missing") {
  expect_refused({0x4E, 0x4B, 1, 9, 0, 0, 0, 100}, "type 9, payload not here yet");
}

TEST_CASE("hostile: a length that promises more than arrives only means waiting") {
  nk::FrameDecoder decoder;
  decoder.feed(Bytes{0x4E, 0x4B, 1, 3, 0, 0, 0, 5, 'a', 'b', 'c', 'd'});
  expect(!decoder.next(), "4 of 5 payload bytes are here: next() must return nullopt");
  decoder.feed(Bytes{'e'});
  expect_frames(drain(decoder, 1), {{MsgType::Telemetry, {'a', 'b', 'c', 'd', 'e'}}}, "after byte 5");
}

TEST_CASE("hostile: fewer than 8 bytes are never judged") {
  nk::FrameDecoder decoder;
  decoder.feed(nk::as_bytes("GET / H"));   // 7 bytes, and clearly not SNP
  expect(!decoder.next(), "with an incomplete header next() must return nullopt");
  decoder.feed(nk::as_bytes("T"));
  CHECK_THROWS(decoder.next(), nk::ParseError);
}

TEST_CASE("hostile: good frames in front of garbage are still delivered") {
  Bytes stream = join({kConversation[0], kConversation[1]});
  for (const std::uint8_t byte : nk::as_bytes("garbage!")) stream.push_back(byte);
  nk::FrameDecoder decoder;
  decoder.feed(stream);
  for (std::size_t i = 0; i < 2; ++i) {
    const auto frame = decoder.next();
    expect(frame.has_value(), "frame " + std::to_string(i) + " is complete and must be returned");
    expect_frames({*frame}, {kConversation[i]}, "before the garbage");
  }
  CHECK_THROWS(decoder.next(), nk::ParseError);
}

// ---- LineDecoder -----------------------------------------------------------------------------

static void expect_lines(const std::vector<std::string>& got, const std::vector<std::string>& wanted,
                         const std::string& how) {
  const auto show = [](const std::vector<std::string>& lines) {
    std::string out;
    for (const std::string& line : lines) {
      out += '[';
      for (const char c : line) out += c == '\r' ? std::string("\\r") : c == '\n' ? std::string("\\n") : std::string(1, c);
      out += ']';
    }
    return out.empty() ? std::string("nothing") : out;
  };
  expect(got == wanted, how + ": got " + show(got) + ", expected " + show(wanted));
}

TEST_CASE("lines: both kinds of ending, and empty lines") {
  nk::LineDecoder decoder;
  decoder.feed(nk::as_bytes("one\r\ntwo\n\n\r\nthr"));
  expect_lines(drain(decoder, 4), {"one", "two", "", ""}, "one feed");
  decoder.feed(nk::as_bytes("ee\n"));
  expect_lines(drain(decoder, 1), {"three"}, "the rest of the line");
}

TEST_CASE("lines: one byte at a time, with \\r and \\n in different feeds") {
  nk::LineDecoder decoder;
  std::vector<std::string> got;
  for (const char c : std::string("red on\r\ngreen off\nx\r\n")) {
    decoder.feed(nk::as_bytes(std::string_view(&c, 1)));
    for (std::string& line : drain(decoder, 1)) got.push_back(std::move(line));
  }
  expect_lines(got, {"red on", "green off", "x"}, "one byte at a time");
}

TEST_CASE("lines: only one \\r, directly before the \\n, is removed") {
  nk::LineDecoder decoder;
  decoder.feed(nk::as_bytes("a\rb\nc\r\r\n"));
  expect_lines(drain(decoder, 2), {"a\rb", "c\r"}, "stray \\r");
}

TEST_CASE("lines: the limit does not count the line ending") {
  nk::LineDecoder decoder(4);
  decoder.feed(nk::as_bytes("abcd\r"));
  expect(!decoder.next(), "\"abcd\\r\" with max_line 4: the \\r may belong to the ending, so return nullopt");
  decoder.feed(nk::as_bytes("\nabcd\n"));
  expect_lines(drain(decoder, 2), {"abcd", "abcd"}, "lines of exactly max_line");
}

TEST_CASE("lines: what was handed out does not stay in memory") {
  const std::string one = std::string(999, 'x') + "\n";
  nk::LineDecoder decoder;
  const std::size_t before = memory_held();
  for (int i = 0; i < 5000; ++i) {
    decoder.feed(nk::as_bytes(one));
    drain(decoder, 1);
  }
  expect_little_memory(before, 5000 * one.size());
}

TEST_CASE("lines: too long is refused, finished or not") {
  nk::LineDecoder finished(4);
  finished.feed(nk::as_bytes("ok\nabcde\n"));
  const auto first = finished.next();
  expect(first == "ok", "the good line before the long one must still be returned");
  CHECK_THROWS(finished.next(), nk::ParseError);

  nk::LineDecoder endless(4);
  endless.feed(nk::as_bytes("abcde"));   // no \n in sight: do not wait for it
  CHECK_THROWS(endless.next(), nk::ParseError);
  CHECK_THROWS(endless.next(), nk::ParseError);   // and the second call says the same

  nk::LineDecoder half_an_end(4);        // the \r was no line ending after all
  half_an_end.feed(nk::as_bytes("abcd\r"));
  expect(!half_an_end.next(), "\"abcd\\r\" with max_line 4 is not too long yet");
  half_an_end.feed(nk::as_bytes("x"));
  CHECK_THROWS(half_an_end.next(), nk::ParseError);

  nk::LineDecoder letters(4);            // three letters, but two bytes each
  letters.feed(nk::as_bytes("\u00e9\u00e9\u00e9\n"));
  CHECK_THROWS(letters.next(), nk::ParseError);

  nk::LineDecoder normal;                // the default limit is 4096
  normal.feed(nk::as_bytes(std::string(4096, 'x')));
  expect(!normal.next(), "4096 bytes are allowed by default");
  normal.feed(nk::as_bytes("x"));
  CHECK_THROWS(normal.next(), nk::ParseError);
}

TEST_MAIN()
