// M09 — finding messages in a TCP byte stream.
//
// SNP, the Simple Node Protocol. Every frame starts with 8 bytes, big-endian:
//   u16 magic 0x4E4B ("NK") | u8 version = 1 | u8 type | u32 payload length | payload ...
#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

#include "nk/bytes.hpp"

namespace nk {

inline constexpr std::uint16_t snp_magic = 0x4E4B;
inline constexpr std::uint8_t snp_version = 1;
inline constexpr std::size_t snp_header_size = 8;
// The length field could promise 4 GB. The limit stops a hostile peer from filling our memory.
inline constexpr std::size_t snp_max_payload = 65536;

enum class MsgType : std::uint8_t { Hello = 1, Ack, Telemetry, Command, Ping, Pong, Error };

struct Frame {
  MsgType type;
  Bytes payload;
};

inline Bytes encode_frame(const Frame& frame) {
  // TODO 1: refuse a payload larger than snp_max_payload with std::length_error (our own bug,
  //         not bad input, hence no ParseError). Then write the 8 header bytes and the payload
  //         with a ByteWriter, and return the bytes.
  (void)frame;   // delete this line; it only keeps the compiler quiet about the unused name
  throw std::logic_error("TODO 1: encode a frame");
}

// Feed it whatever recv() returned, then call next() until it returns nullopt.
// After a ParseError the stream cannot be repaired, because nobody knows where the next frame
// starts: close the connection.
class FrameDecoder {
 public:
  void feed(ByteView data) {
    // TODO 2: remove the first consumed_ bytes of buffer_ (next() has already handed them out),
    //         set consumed_ back to 0, then append data. No checks here: feed() never judges.
    (void)data;
    throw std::logic_error("TODO 2: keep the bytes that arrived");
  }

  std::optional<Frame> next() {
    const ByteView waiting = ByteView(buffer_).subspan(consumed_);

    // TODO 3: if the header is not complete yet, return std::nullopt. Otherwise read the four
    //         header fields with a ByteReader and check each one: magic, version, type (Hello up
    //         to Error), length (at most snp_max_payload). Wrong: throw ParseError. Do it now,
    //         before waiting for the payload: reject nonsense as early as possible.

    // TODO 4: if the payload is not complete yet, return std::nullopt and change nothing.
    //         Otherwise advance consumed_ past header and payload, and return the Frame.
    (void)waiting;
    throw std::logic_error("TODO 3 and 4: decode a frame");
  }

 private:
  Bytes buffer_;
  std::size_t consumed_ = 0;   // bytes at the front that next() has already handed out
};

// The same idea for text protocols: one message per line. Returns lines without "\n" or "\r\n".
// next() throws ParseError as soon as a line is longer than max_line, even if its end has not
// arrived yet; otherwise a peer that never sends "\n" would fill our memory.
class LineDecoder {
 public:
  explicit LineDecoder(std::size_t max_line = 4096) : max_line_(max_line) {}

  void feed(ByteView data) {
    // TODO 5: the same as TODO 2, but buffer_ is a std::string here.
    (void)data;
    throw std::logic_error("TODO 5: keep the text that arrived");
  }

  std::optional<std::string> next() {
    const std::string_view waiting = std::string_view(buffer_).substr(consumed_);

    // TODO 6: find '\n' in waiting. The line is everything before it, or all of waiting if there
    //         is no '\n' yet. Remove one '\r' from its end, if there is one: the line ending does
    //         not count towards the limit, and a '\r' at the very end may be half of one. Then, if
    //         the line is longer than max_line_, throw ParseError, finished or not. No '\n' yet:
    //         return std::nullopt. Otherwise advance consumed_ past the '\n' and return the line.
    (void)waiting;
    throw std::logic_error("TODO 6: decode a line");
  }

 private:
  std::string buffer_;
  std::size_t consumed_ = 0;
  std::size_t max_line_;
};

}  // namespace nk
