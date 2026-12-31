// Reads the first eight bytes of several callers. Which of them speak SNP?
#include <cstdint>
#include <iostream>
#include <string>

#include "nk/bytes.hpp"

enum class MsgType : std::uint8_t { Hello = 1, Ack, Telemetry, Command, Ping, Pong, Error };

nk::Bytes make_header(MsgType type, std::uint32_t payload_length) {
  return nk::ByteWriter()
      .u16(0x4E4B)                            // magic: "NK"
      .u8(1)                                  // version
      .u8(static_cast<std::uint8_t>(type))
      .u32(payload_length)                    // what follows. These eight bytes do not count
      .take();
}

std::string judge(nk::ByteView header) {
  nk::ByteReader reader(header);
  if (reader.u16() != 0x4E4B) return "not SNP";
  const int version = reader.u8();
  if (version != 1) return "SNP, but version " + std::to_string(version);
  const int type = reader.u8();
  if (type < static_cast<int>(MsgType::Hello) || type > static_cast<int>(MsgType::Error)) {
    return "SNP, but there is no type " + std::to_string(type);
  }
  return "SNP, type " + std::to_string(type) + ", " + std::to_string(reader.u32()) + " bytes follow";
}

void meet(const std::string& who, const nk::Bytes& header) {
  // What a receiver would believe that looks at the length and at nothing else.
  const std::uint32_t length = nk::ByteReader(nk::ByteView(header).subspan(4)).u32();
  std::cout << who << "\n" << nk::hexdump(header) << "    " << judge(header)
            << ". Read as a length, the last four bytes say " << length << "\n";
}

int main() {
  meet("our hub, with the command \"red on\"", make_header(MsgType::Command, 6));
  meet("a web browser", {'G', 'E', 'T', ' ', '/', ' ', 'H', 'T'});
  meet("a hub from next year", {0x4e, 0x4b, 0x02, 0x04, 0x00, 0x06, 0x00, 0x01});
  meet("a hub with a new idea", {0x4e, 0x4b, 0x01, 0x09, 0x00, 0x00, 0x00, 0x06});
}
