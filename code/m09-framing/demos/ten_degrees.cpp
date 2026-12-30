// Three raw readings of the TMP102, sent in two ways: with an end mark, and with a length in front.
#include <iostream>
#include <vector>

#include "nk/bytes.hpp"
#include "nk/sensor.hpp"

constexpr std::uint8_t newline = 0x0a;

// Two bytes each, as the sensor sends them (module 05): 9, 10 and 11 degrees.
const std::vector<nk::Bytes> readings{{0x09, 0x00}, {0x0a, 0x00}, {0x0b, 0x00}};

nk::Bytes with_end_marks() {
  nk::ByteWriter out;
  for (const nk::Bytes& reading : readings) out.bytes(reading).u8(newline);
  return out.take();
}

nk::Bytes with_lengths() {
  nk::ByteWriter out;
  for (const nk::Bytes& reading : readings) {
    out.u8(static_cast<std::uint8_t>(reading.size())).bytes(reading);
  }
  return out.take();
}

void show(nk::ByteView message) {
  std::cout << "    " << message.size() << " bytes: ";
  if (message.size() == 2) {
    std::cout << nk::decode_tmp102(message) << " C\n";
  } else {
    std::cout << "that is no reading\n";
  }
}

int main() {
  const nk::Bytes marked = with_end_marks();
  std::cout << "a newline behind each reading\n" << nk::hexdump(marked);
  nk::Bytes message;
  for (const std::uint8_t byte : marked) {
    if (byte == newline) {   // is this the end mark, or a part of the reading? Nobody can tell
      show(message);
      message.clear();
    } else {
      message.push_back(byte);
    }
  }

  const nk::Bytes measured = with_lengths();
  std::cout << "a length in front of each reading\n" << nk::hexdump(measured);
  nk::ByteReader reader(measured);
  while (reader.remaining() > 0) {
    const std::size_t length = reader.u8();
    show(reader.bytes(length));   // take that many, and do not look at them
  }
}
