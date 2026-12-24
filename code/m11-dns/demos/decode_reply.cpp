// Takes a recorded DNS answer apart, field by field, and prints where each field stands.
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <string>

#include "nk/bytes.hpp"
#include "nk/ipv4.hpp"

// A real answer for www.example.com, published in "Implement DNS in a weekend" by Julia Evans.
const nk::Bytes recorded = {
    0x60, 0x56, 0x81, 0x80, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x03,
    0x77, 0x77, 0x77, 0x07, 0x65, 0x78, 0x61, 0x6d, 0x70, 0x6c, 0x65, 0x03, 0x63,
    0x6f, 0x6d, 0x00, 0x00, 0x01, 0x00, 0x01, 0xc0, 0x0c, 0x00, 0x01, 0x00, 0x01,
    0x00, 0x00, 0x52, 0x9b, 0x00, 0x04, 0x5d, 0xb8, 0xd8, 0x22};

void line(std::size_t offset, const std::string& field, const std::string& meaning) {
  std::cout << std::setw(3) << offset << "  " << std::left << std::setw(16) << field << std::right
            << meaning << "\n";
}

std::string hex(std::uint32_t value) {
  std::string text = "0x";
  for (int shift = 12; shift >= 0; shift -= 4) text += "0123456789abcdef"[value >> shift & 0xF];
  return text;
}

// Prints one name as it stands in the message. A pointer is reported, not followed.
void show_name(nk::ByteReader& in) {
  while (true) {
    const std::size_t offset = in.position();
    const std::uint8_t length = in.u8();
    if (length == 0) return line(offset, "name", "end of the name");
    if ((length & 0xC0) == 0xC0) {
      const unsigned target = (length & 0x3Fu) << 8 | in.u8();
      return line(offset, "name", "pointer: the name stands at offset " + std::to_string(target));
    }
    line(offset, "name", "label \"" + nk::to_text(in.bytes(length)) + "\"");
  }
}

void show_u16(nk::ByteReader& in, const std::string& field) {
  const std::size_t offset = in.position();
  line(offset, field, std::to_string(in.u16()));
}

int main() {
  nk::ByteReader in(recorded);

  std::cout << "--- header\n";
  line(0, "id", hex(in.u16()));
  const std::uint16_t flags = in.u16();
  line(2, "flags", hex(flags) + ((flags & 0x8000) != 0 ? ", an answer" : ", a question") +
                       ", rcode " + std::to_string(flags & 0x000F));
  show_u16(in, "questions");
  show_u16(in, "answers");
  show_u16(in, "authority");
  show_u16(in, "additional");

  std::cout << "--- question\n";
  show_name(in);
  show_u16(in, "type");
  show_u16(in, "class");

  std::cout << "--- answer\n";
  show_name(in);
  show_u16(in, "type");
  show_u16(in, "class");
  const std::size_t ttl_at = in.position();
  line(ttl_at, "ttl", std::to_string(in.u32()) + " seconds");
  show_u16(in, "data length");
  const std::size_t data_at = in.position();
  line(data_at, "data", nk::Ipv4Addr{in.u32()}.to_string());
  std::cout << in.remaining() << " bytes left over\n";
}
