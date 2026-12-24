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
  // Too much payload is a bug in our own program and not bad input, hence no ParseError.
  if (frame.payload.size() > snp_max_payload) throw std::length_error("SNP payload too large");
  return ByteWriter()
      .u16(snp_magic)
      .u8(snp_version)
      .u8(static_cast<std::uint8_t>(frame.type))
      .u32(static_cast<std::uint32_t>(frame.payload.size()))
      .bytes(frame.payload)
      .take();
}

// Feed it whatever recv() returned, then call next() until it returns nullopt.
// After a ParseError the stream cannot be repaired, because nobody knows where the next frame
// starts: close the connection.
class FrameDecoder {
 public:
  void feed(ByteView data) {
    // Remove finished frames here, once per feed. Removing each one in next() would move the
    // rest of the buffer again for every frame.
    buffer_.erase(buffer_.begin(), buffer_.begin() + static_cast<std::ptrdiff_t>(consumed_));
    consumed_ = 0;
    buffer_.insert(buffer_.end(), data.begin(), data.end());
  }

  std::optional<Frame> next() {
    const ByteView waiting = ByteView(buffer_).subspan(consumed_);
    if (waiting.size() < snp_header_size) return std::nullopt;

    // Check the header before waiting for the payload: reject nonsense as early as possible.
    ByteReader reader(waiting);
    if (reader.u16() != snp_magic) throw ParseError("SNP: bad magic");
    if (reader.u8() != snp_version) throw ParseError("SNP: unknown version");
    const std::uint8_t type = reader.u8();
    if (type < static_cast<std::uint8_t>(MsgType::Hello) || type > static_cast<std::uint8_t>(MsgType::Error)) {
      throw ParseError("SNP: unknown message type");
    }
    const std::uint32_t length = reader.u32();
    if (length > snp_max_payload) throw ParseError("SNP: payload too large");

    if (reader.remaining() < length) return std::nullopt;   // the rest is still on its way
    const ByteView payload = reader.bytes(length);
    consumed_ += reader.position();
    return Frame{static_cast<MsgType>(type), Bytes(payload.begin(), payload.end())};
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
    buffer_.erase(0, consumed_);
    consumed_ = 0;
    buffer_.append(data.begin(), data.end());
  }

  std::optional<std::string> next() {
    const std::string_view waiting = std::string_view(buffer_).substr(consumed_);
    const std::size_t newline = waiting.find('\n');
    std::string_view line = waiting.substr(0, newline);   // everything, if there is no newline yet
    if (line.ends_with('\r')) line.remove_suffix(1);
    if (line.size() > max_line_) throw ParseError("line too long");
    if (newline == std::string_view::npos) return std::nullopt;
    consumed_ += newline + 1;
    return std::string(line);
  }

 private:
  std::string buffer_;
  std::size_t consumed_ = 0;
  std::size_t max_line_;
};

}  // namespace nk
