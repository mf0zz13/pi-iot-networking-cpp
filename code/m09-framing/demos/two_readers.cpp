// Two people have read the same page. It says: "length, u32: the length of the message".
// Anna counts the header, Ben does not. Each of them has tested their own program.
#include <cstdint>
#include <iostream>
#include <string>
#include <string_view>

#include "nk/bytes.hpp"

constexpr std::size_t header_size = 8;

nk::Bytes two_commands(bool header_counts) {
  nk::ByteWriter out;
  for (const std::string_view text : {"red on", "green on"}) {
    const std::size_t length = text.size() + (header_counts ? header_size : 0);
    out.u16(0x4E4B).u8(1).u8(4).u32(static_cast<std::uint32_t>(length)).text(text);
  }
  return out.take();
}

void read(const std::string& who, nk::ByteView stream, bool header_counts) {
  std::cout << who << "\n";
  nk::ByteReader reader(stream);
  try {
    while (reader.remaining() > 0) {
      if (reader.u16() != 0x4E4B) throw nk::ParseError("wrong magic");
      reader.bytes(2);   // version and type
      const std::uint32_t length = reader.u32();
      const nk::ByteView payload = reader.bytes(length - (header_counts ? header_size : 0));
      std::cout << "  a command of " << payload.size() << " bytes\n" << nk::hexdump(payload);
    }
  } catch (const nk::ParseError& problem) {
    std::cout << "  refused: " << problem.what() << "\n";
  }
}

int main() {
  read("Anna reads Anna", two_commands(true), true);
  read("Ben reads Ben", two_commands(false), false);
  read("Ben reads Anna", two_commands(true), false);
}
