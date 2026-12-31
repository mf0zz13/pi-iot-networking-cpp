// A header is wrong. Hang up, or skip ahead to the next "NK"? Both receivers get the same bytes.
#include <cstdint>
#include <iostream>
#include <string_view>

#include "nk/bytes.hpp"

constexpr std::uint8_t hello = 1, command = 4, ping = 5;
constexpr std::size_t mistake = 1;   // by so much the length of the hello is too large in the second half

// `length` is a parameter of its own, so that a sender in this demo can get it wrong.
void write_frame(nk::ByteWriter& out, std::uint8_t type, nk::ByteView payload, std::size_t length) {
  out.u16(0x4E4B).u8(1).u8(type).u32(static_cast<std::uint32_t>(length)).bytes(payload);
}

nk::Bytes stream(std::size_t too_much) {
  // A ping may carry any bytes, and the answer brings them back. This one carries bytes that
  // look like a frame of their own: the command "red on".
  nk::ByteWriter cargo;
  write_frame(cargo, command, nk::as_bytes("red on"), 6);
  nk::ByteWriter out;
  write_frame(out, hello, nk::as_bytes("hub"), 3 + too_much);
  write_frame(out, ping, cargo.view(), cargo.size());
  return out.take();
}

void receive(nk::ByteView data, bool skips_ahead) {
  std::size_t at = 0;
  std::size_t skipped = 0;
  while (data.size() - at >= 8) {
    nk::ByteReader reader(data.subspan(at));
    if (reader.u16() != 0x4E4B) {
      if (!skips_ahead) {
        std::cout << "    wrong header: hang up\n";
        return;
      }
      ++at;   // perhaps it begins one byte later?
      ++skipped;
      continue;
    }
    if (skipped > 0) std::cout << "    wrong header: skipped " << skipped << " bytes, found an NK\n";
    skipped = 0;
    reader.u8();   // the version
    const int type = reader.u8();
    const nk::ByteView payload = reader.bytes(reader.u32());
    if (type == hello) std::cout << "    hello from " << payload.size() << " bytes of name\n";
    if (type == ping) std::cout << "    ping with " << payload.size() << " bytes\n";
    if (type == command) std::cout << "    COMMAND \"" << nk::to_text(payload) << "\": a device would obey now\n";
    at += reader.position();
  }
}

int main() {
  std::cout << "every length is right\n  hangs up on errors\n";
  receive(stream(0), false);
  std::cout << "  skips ahead\n";
  receive(stream(0), true);
  std::cout << "the length of the hello is too large by " << mistake << "\n  hangs up on errors\n";
  receive(stream(mistake), false);
  std::cout << "  skips ahead\n";
  receive(stream(mistake), true);
}
