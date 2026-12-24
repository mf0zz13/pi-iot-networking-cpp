// Builds the question "what is the address of www.example.com?" and shows its bytes.
#include <iostream>
#include <string_view>

#include "nk/bytes.hpp"

// One part of a name: its length, then its characters.
void put_label(nk::ByteWriter& out, std::string_view label) {
  out.u8(static_cast<std::uint8_t>(label.size())).text(label);
}

int main() {
  nk::ByteWriter out;

  // Header: six numbers of 16 bits.
  out.u16(0x6056);   // id: any number; the answer must repeat it
  out.u16(0x0100);   // flags: "recursion desired", please do the whole search for me
  out.u16(1);        // one question follows
  out.u16(0);        // no answers: we are asking
  out.u16(0);        // no authority records
  out.u16(0);        // no additional records

  // Question: name, type, class.
  put_label(out, "www");
  put_label(out, "example");
  put_label(out, "com");
  out.u8(0);         // a label of length 0 ends the name
  out.u16(1);        // type A: an IPv4 address
  out.u16(1);        // class IN: the internet

  std::cout << out.size() << " bytes\n" << nk::hexdump(out.view());
}
