// One frame, read field by field. It comes from the node of the lab, with the simulated sensor.
#include <cstdint>
#include <iostream>
#include <string>

#include "nk/bytes.hpp"

int main() {
  const nk::Bytes frame{
      0x4e, 0x4b, 0x01, 0x03, 0x00, 0x00, 0x00, 0x17,   // header
      0x00, 0x00, 0x01, 0xa2, 0xa6, 0x5b, 0x52, 0x23,   // payload: time
      0x00, 0x00, 0x54, 0x72,                           // payload: value
      0x74, 0x65, 0x6d, 0x70, 0x65, 0x72, 0x61, 0x74, 0x75, 0x72, 0x65};
  std::cout << nk::hexdump(frame) << "\n";

  nk::ByteReader reader(frame);
  try {
    // The header says what follows. Check it before believing any of it.
    if (reader.u16() != 0x4E4B) throw nk::ParseError("not an SNP frame");
    if (reader.u8() != 1) throw nk::ParseError("a version we do not speak");
    const int type = reader.u8();
    const std::uint32_t length = reader.u32();
    std::cout << "type " << type << ", payload of " << length << " bytes\n";
    if (type != 3) throw nk::ParseError("not Telemetry, and we can read nothing else");

    // From here on we read only inside the payload, whatever comes after it.
    nk::ByteReader payload(reader.bytes(length));
    const std::uint64_t unix_ms = payload.u64();
    const double value = nk::sign_extend(payload.u32(), 32) / 1000.0;
    const std::string metric = nk::to_text(payload.bytes(payload.remaining()));
    std::cout << metric << " = " << value << " at " << unix_ms << "\n";
    std::cout << reader.remaining() << " bytes left over\n";
  } catch (const nk::ParseError& problem) {
    std::cout << "refused: " << problem.what() << "\n";
    return 1;
  }
}
