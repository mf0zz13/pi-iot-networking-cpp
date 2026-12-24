// Three datagrams claim to be the answer to one question. Only one of them is.
// Client, server and stranger are three sockets of this one program, all on 127.0.0.1.
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <random>
#include <string>

#include "nk/address.hpp"
#include "nk/bytes.hpp"
#include "nk/tcp_server.hpp"   // local_port()
#include "nk/udp.hpp"

using namespace std::chrono_literals;

nk::SocketAddress address_of(const nk::UniqueFd& socket) {
  return nk::resolve("127.0.0.1", nk::local_port(socket.get()), SOCK_DGRAM).front();
}

// The question "pi.example A?" behind a header with this id.
nk::Bytes make_query(std::uint16_t id) {
  nk::ByteWriter out;
  out.u16(id).u16(0x0100).u16(1).u16(0).u16(0).u16(0);
  out.u8(2).text("pi").u8(7).text("example").u8(0).u16(1).u16(1);
  return out.take();
}

// The query again, turned into an answer: other flags, and one A record at the end.
nk::Bytes make_answer(nk::ByteView query, std::uint32_t address) {
  nk::ByteWriter out;
  out.bytes(query.first(2)).u16(0x8180).u16(1).u16(1).u16(0).u16(0);
  out.bytes(query.subspan(12));
  out.u16(0xC00C).u16(1).u16(1).u32(60).u16(4).u32(address);
  return out.take();
}

std::string verdict(nk::ByteView query, const nk::SocketAddress& asked, const nk::Datagram& reply) {
  if (reply.from.to_string() != asked.to_string()) return "refused: not from the server we asked";
  if (reply.data.size() < query.size()) return "refused: too short";
  if (!std::equal(query.begin(), query.begin() + 2, reply.data.begin())) return "refused: wrong id";
  if (!std::equal(query.begin() + 12, query.end(), reply.data.begin() + 12)) {
    return "refused: answers another question";
  }
  return "accepted";
}

int main() {
  const nk::UniqueFd server = nk::udp_bind(0);
  const nk::UniqueFd stranger = nk::udp_bind(0);
  const nk::UniqueFd client = nk::udp_socket();

  std::random_device random;   // numbers that nobody can predict, from the kernel
  const nk::Bytes query = make_query(static_cast<std::uint16_t>(random()));
  nk::udp_send(client.get(), address_of(server), query);

  // The server receives the question. The address it came from is where answers must go.
  const auto received = nk::udp_receive(server.get(), 1s);
  if (!received) return 1;
  const nk::Bytes honest = make_answer(received->data, 0xC0A80132);   // 192.168.1.50
  const nk::Bytes evil = make_answer(received->data, 0x06060606);     // 6.6.6.6
  nk::Bytes guessed = evil;
  guessed[0] ^= 0xFF;                                                 // the id is not ours

  nk::udp_send(stranger.get(), received->from, evil);    // knows the id, wrong sender
  nk::udp_send(server.get(), received->from, guessed);   // right sender, wrong id
  nk::udp_send(server.get(), received->from, honest);

  while (const auto reply = nk::udp_receive(client.get(), 200ms)) {
    const nk::ByteView data = reply->data;
    const std::uint32_t value = nk::ByteReader(data.last(4)).u32();
    std::cout << std::left << std::setw(13) << nk::Ipv4Addr{value}.to_string()
              << verdict(query, address_of(server), *reply) << "\n";
  }
  std::cout << "nothing more within 200 ms\n";
}
