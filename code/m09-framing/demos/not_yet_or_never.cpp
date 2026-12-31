// Three senders, byte by byte. When does a receiver know enough?
#include <cstdint>
#include <iostream>
#include <string>

#include "nk/bytes.hpp"

enum class Verdict { NotYet, Never, Complete };

// The right order: is the header here? Is it good? Is the payload here?
Verdict header_first(nk::ByteView waiting) {
  if (waiting.size() < 8) return Verdict::NotYet;
  nk::ByteReader reader(waiting);
  if (reader.u16() != 0x4E4B) return Verdict::Never;
  if (reader.u8() != 1) return Verdict::Never;
  const int type = reader.u8();
  if (type < 1 || type > 7) return Verdict::Never;
  const std::uint32_t length = reader.u32();
  if (length > 65536) return Verdict::Never;
  return reader.remaining() < length ? Verdict::NotYet : Verdict::Complete;
}

// The tempting order: first collect everything, then look at it.
Verdict payload_first(nk::ByteView waiting) {
  if (waiting.size() < 8) return Verdict::NotYet;
  nk::ByteReader reader(waiting);
  reader.bytes(4);
  const std::uint32_t length = reader.u32();
  if (reader.remaining() < length) return Verdict::NotYet;
  return header_first(waiting);
}

void watch(const std::string& who, const nk::Bytes& sent, Verdict (*judge)(nk::ByteView)) {
  std::cout << "  " << who;
  for (std::size_t arrived = 1; arrived <= sent.size(); ++arrived) {
    const Verdict verdict = judge(nk::ByteView(sent).first(arrived));
    if (verdict == Verdict::NotYet) continue;
    std::cout << (verdict == Verdict::Never ? "never" : "complete") << ", after " << arrived << " bytes\n";
    return;
  }
  std::cout << "still \"not yet\" after " << sent.size() << " bytes\n";
}

int main() {
  const nk::Bytes hub{0x4e, 0x4b, 1, 4, 0, 0, 0, 6, 'r', 'e', 'd', ' ', 'o', 'n'};
  const std::string request = "GET / HTTP/1.1\r\nHost: sentinel.local:7009\r\n\r\n";
  const nk::Bytes browser(request.begin(), request.end());
  nk::Bytes liar{0x4e, 0x4b, 1, 3, 0xff, 0xff, 0xff, 0xff};
  liar.resize(1'000'000, 'x');   // announces 4 GiB, and has begun to send them

  std::cout << "first the header, then the payload\n";
  watch("our hub     ", hub, header_first);
  watch("web browser ", browser, header_first);
  watch("liar        ", liar, header_first);
  std::cout << "first the payload, then the header\n";
  watch("our hub     ", hub, payload_first);
  watch("web browser ", browser, payload_first);
  watch("liar        ", liar, payload_first);
}
