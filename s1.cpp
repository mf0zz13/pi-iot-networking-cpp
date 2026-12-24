#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>

#include <chrono>
#include <cstdint>
#include <iostream>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>

#include "nk/address.hpp"
#include "nk/bench.hpp"
#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/ipv4.hpp"
#include "nk/unique_fd.hpp"

const std::string group = "239.255.42.42";
constexpr std::uint16_t bell_port = 7040;

// ---- step 1: the message -----------------------------------------------------------

struct Ring {
  std::uint32_t session;   // chosen anew at every start of the bell
  std::uint32_t number;
};

nk::Bytes encode_ring(const Ring& ring) {
  return nk::ByteWriter().text("BELL").u32(ring.session).u32(ring.number).take();
}

Ring parse_ring(nk::ByteView datagram) {
  nk::ByteReader reader(datagram);
  if (nk::to_text(reader.bytes(4)) != "BELL") throw nk::ParseError("not a bell");
  const std::uint32_t session = reader.u32();
  const std::uint32_t number = reader.u32();
  if (reader.remaining() != 0) throw nk::ParseError("too long");
  return {session, number};
}
int main() {
  std::cout << nk::hexdump(encode_ring({0xAABBCCDD, 7}));
}
