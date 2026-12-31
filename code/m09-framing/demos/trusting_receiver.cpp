// What a length field can do to a receiver that believes it.
#include <cstdint>
#include <iostream>

#include "memory.hpp"
#include "nk/bytes.hpp"

constexpr std::uint32_t max_payload = 65536;

// Skips magic, version and type. This demo is about the last field of the header.
std::uint32_t announced_length(nk::ByteView header) {
  nk::ByteReader reader(header);
  reader.bytes(4);
  return reader.u32();
}

nk::Bytes trusting_receiver(nk::ByteView header) {
  return nk::Bytes(announced_length(header));   // make room for the payload that will come
}

nk::Bytes careful_receiver(nk::ByteView header) {
  const std::uint32_t length = announced_length(header);
  if (length > max_payload) throw nk::ParseError("payload too large");
  return nk::Bytes(length);
}

int main() {
  // Eight bytes from a stranger. The length field says 0x04000000, and that is 64 MiB.
  const nk::Bytes hostile{0x4E, 0x4B, 1, 3, 0x04, 0x00, 0x00, 0x00};

  const long before = memory_in_use();
  {
    const nk::Bytes room = trusting_receiver(hostile);
    std::cout << "trusting: " << hostile.size() << " bytes received, memory grew by "
              << (memory_in_use() - before) / 1024 << " MiB\n";
  }
  try {
    careful_receiver(hostile);
  } catch (const nk::ParseError& problem) {
    std::cout << "careful:  " << hostile.size() << " bytes received, refused: "
              << problem.what() << "\n";
  }
}
