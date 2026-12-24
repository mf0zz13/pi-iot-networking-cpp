// Follows compression pointers through a message and shows every jump: first in a genuine
// answer, then in messages that were made to trap a careless program.
#include <cstdint>
#include <iostream>
#include <string>

#include "nk/bytes.hpp"

// The answer for mcclellan.cs.miami.edu, from a page of the University of Miami (2009).
const nk::Bytes genuine = {
    0xab, 0xc9, 0x85, 0x80, 0x00, 0x01, 0x00, 0x01, 0x00, 0x02, 0x00, 0x01,              //  0 header
    0x09, 'm', 'c', 'c', 'l', 'e', 'l', 'l', 'a', 'n', 0x02, 'c', 's',                   // 12 question
    0x05, 'm', 'i', 'a', 'm', 'i', 0x03, 'e', 'd', 'u', 0x00, 0x00, 0x01, 0x00, 0x01,
    0xc0, 0x0c, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00, 0x0e, 0x10, 0x00, 0x04,              // 40 answer
    0xac, 0x14, 0x00, 0x06,
    0xc0, 0x16, 0x00, 0x02, 0x00, 0x01, 0x00, 0x00, 0x0e, 0x10, 0x00, 0x08,              // 56 authority
    0x05, 'd', 'a', 'v', 'i', 's', 0xc0, 0x16,
    0xc0, 0x16, 0x00, 0x02, 0x00, 0x01, 0x00, 0x00, 0x0e, 0x10, 0x00, 0x02, 0xc0, 0x0c,  // 76 authority
    0xc0, 0x44, 0x00, 0x01, 0x00, 0x01, 0x00, 0x01, 0x51, 0x80, 0x00, 0x04,              // 90 additional
    0xac, 0x13, 0x00, 0x03};

// Trusts every pointer, except that it gives up after ten jumps.
void trace(nk::ByteView message, std::size_t start) {
  std::cout << "name at " << start << ":";
  nk::ByteReader in(message);
  in.bytes(start);
  try {
    for (int jumps = 0; jumps < 10;) {
      const std::uint8_t length = in.u8();
      if (length == 0) {
        std::cout << " end\n";
        return;
      }
      if ((length & 0xC0) == 0xC0) {
        const std::size_t target = static_cast<std::size_t>(length & 0x3F) << 8 | in.u8();
        std::cout << " ->" << target;
        in = nk::ByteReader(message);
        in.bytes(target);
        ++jumps;
      } else {
        std::cout << " " << nk::to_text(in.bytes(length));
      }
    }
    std::cout << " ... still going\n";
  } catch (const nk::ParseError& error) {
    std::cout << " stopped: " << error.what() << "\n";
  }
}

int main() {
  std::cout << "genuine message, " << genuine.size() << " bytes\n";
  trace(genuine, 40);
  trace(genuine, 68);
  trace(genuine, 90);

  std::cout << "traps\n";
  trace(nk::Bytes{0xc0, 0x00}, 0);                                // points to itself
  trace(nk::Bytes{0xc0, 0x02, 0xc0, 0x00}, 0);                    // two that point at each other
  trace(nk::Bytes{0x03, 'h', 'a', '!', 0xc0, 0x00}, 0);           // grows with every round
  trace(nk::Bytes{0xc3, 0xff}, 0);                                // points outside the message
}
