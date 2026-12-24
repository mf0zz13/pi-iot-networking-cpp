// M11 — a small DNS client that speaks the protocol itself (RFC 1035).
#pragma once
#include <arpa/inet.h>
#include <sys/socket.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "nk/address.hpp"
#include "nk/bytes.hpp"
#include "nk/ipv4.hpp"
#include "nk/udp.hpp"
#include "nk/unique_fd.hpp"

namespace nk {

enum class DnsType : std::uint16_t { A = 1, CNAME = 5, TXT = 16, AAAA = 28 };

struct DnsRecord {
  std::string name;
  std::uint16_t type;   // a plain number: servers may send types that DnsType does not list
  std::uint32_t ttl;    // how many seconds the answer may be cached
  std::string value;    // an address, a name or text; "(N bytes)" for types we do not know
};

struct DnsResponse {
  std::uint16_t id;
  unsigned rcode;       // 0 = no error, 3 = the name does not exist
  bool truncated;       // the full answer did not fit; the answers here may be incomplete
  std::vector<DnsRecord> answers;
};

inline constexpr std::size_t dns_header_size = 12;

// "pi.example" becomes 2 'p' 'i' 7 'e' 'x' 'a' 'm' 'p' 'l' 'e' 0.
inline Bytes encode_dns_query(std::uint16_t id, std::string_view name, DnsType type) {
  ByteWriter out;
  out.u16(id);
  out.u16(0x0100);                 // flags: only RD, "recursion desired": please find it for me
  out.u16(1).u16(0).u16(0).u16(0); // one question; no answer, authority or additional records

  if (name.ends_with('.')) name.remove_suffix(1);   // "example.com." is the same name
  // TODO 1: write every label of `name` with its length in front.
  //   ParseError if the name is longer than 253 characters, or if a label is empty or longer
  //   than 63 characters. (The dot at the end is already gone, and the final 0 is below.)
  (void)name;
  throw std::logic_error("TODO 1: encode_dns_query");
  out.u8(0);                       // the empty label ends the name
  out.u16(static_cast<std::uint16_t>(type));
  out.u16(1);                      // class IN, the internet
  return out.take();
}

namespace detail {

// Reads a name at the reader's position. To save space a name can end with a pointer: two
// bytes, the top two bits set, meaning "continue at this offset of the message".
// `reader` must be reading `message` from its beginning.
inline std::string read_dns_name(ByteView message, ByteReader& reader) {
  std::string name;
  std::size_t wire_size = 1;                  // the final zero byte
  std::size_t chunk_start = reader.position();
  ByteReader elsewhere(message);
  ByteReader* source = &reader;               // moves to `elsewhere` at the first pointer

  while (true) {
    const std::uint8_t length = source->u8();
    if (length == 0) break;

    if ((length & 0xC0) == 0xC0) {
      // TODO 3: a pointer. Work out the target from `length` and the next byte.
      //   ParseError if the target is not before `chunk_start`.
      //   Then remember the new `chunk_start`, let `elsewhere` stand at the target, let
      //   `source` point to it, and go on with the loop.
      (void)chunk_start;
      throw std::logic_error("TODO 3: follow a compression pointer");
    }
    // TODO 2: an ordinary label of `length` bytes.
    //   ParseError if `length` is above 63, or if `wire_size` would grow beyond 255 (this label
    //   adds 1 + length to it).
    //   Append a '.' if `name` already has something in it, then the characters. Bytes that are
    //   not visible ASCII (0x21 to 0x7E), and dots inside a label, become '?'.
    (void)wire_size;
    throw std::logic_error("TODO 2: read a label");
  }
  return name.empty() ? "." : name;
}

// Turns the data of one record into text. The reader stands at the start of the data.
inline std::string read_dns_value(ByteView message, ByteReader& reader, std::uint16_t type,
                                  std::size_t length) {
  if (type == static_cast<std::uint16_t>(DnsType::CNAME)) return read_dns_name(message, reader);

  const ByteView data = reader.bytes(length);
  if (type == static_cast<std::uint16_t>(DnsType::A)) {
    // TODO 4a: the address as text. ParseError if there are not exactly 4 bytes.
    (void)data;
    throw std::logic_error("TODO 4a: the value of an A record");
  }
  if (type == static_cast<std::uint16_t>(DnsType::AAAA)) {
    if (length != 16) throw ParseError("DNS: an AAAA record must have 16 bytes");
    char text[INET6_ADDRSTRLEN];
    ::inet_ntop(AF_INET6, data.data(), text, sizeof text);
    return text;
  }
  if (type == static_cast<std::uint16_t>(DnsType::TXT)) {
    // Text comes in pieces of at most 255 bytes, each with its length in front. Join them.
    // The owner of the domain can put any bytes in here: be careful where you print it.
    // TODO 4b: return the joined pieces.
    throw std::logic_error("TODO 4b: the value of a TXT record");
  }
  return '(' + std::to_string(length) + " bytes)";
}

}  // namespace detail

inline DnsResponse parse_dns_response(ByteView message) {
  ByteReader reader(message);
  DnsResponse response{};
  response.id = reader.u16();
  const std::uint16_t flags = reader.u16();
  // TODO 5: ParseError if bit 0x8000 says that this is a question. Take `truncated` (bit 0x0200)
  //   and `rcode` (the lowest four bits) out of `flags`.
  (void)flags;
  throw std::logic_error("TODO 5: the flags of a response");

  const std::uint16_t questions = reader.u16();
  const std::uint16_t answers = reader.u16();
  reader.u16();   // authority and additional records come after the answers: not needed
  reader.u16();

  for (unsigned i = 0; i < questions; ++i) {   // the server repeats our question: skip it
    detail::read_dns_name(message, reader);
    reader.u32();
  }

  // The counts come from the network. They only limit the loop; memory is not reserved from
  // them, and a count that is too high ends in a ParseError when the data runs out.
  for (unsigned i = 0; i < answers; ++i) {
    // A truncated message may simply stop between two records.
    if (response.truncated && reader.remaining() == 0) break;
    // TODO 6: read one record: name, type, class (not kept), TTL, data length, data.
    //   detail::read_dns_value turns the data into text.
    //   ParseError if that used more or fewer bytes than the data length promised.
    //   Then add the record to `response.answers`.
    throw std::logic_error("TODO 6: read one answer record");
  }
  return response;
}

namespace detail {

// Anybody can send us a datagram that claims to be the answer. Accept it only if the id and
// the question are ours. Servers may change upper and lower case in the name.
inline bool answers_dns_query(ByteView query, ByteView reply) {
  // TODO 7: true if `reply` is at least as long as `query`, starts with the same two id bytes,
  //   and repeats our question. The question is everything in `query` from offset
  //   dns_header_size to the end; it stands at the same offset in the reply.
  //   'A' to 'Z' count as equal to 'a' to 'z'.
  (void)query;
  (void)reply;
  throw std::logic_error("TODO 7: answers_dns_query");
}

}  // namespace detail

// Asks `server` (an IPv4 address such as "1.1.1.1") one question. Returns nullopt when no
// answer came in time: UDP loses packets, so the caller may want to try again.
inline std::optional<DnsResponse> dns_lookup(const std::string& server, const std::string& name,
                                             DnsType type, std::chrono::milliseconds timeout,
                                             std::uint16_t server_port = 53) {
  using Clock = std::chrono::steady_clock;
  const auto addresses = resolve(server, server_port, SOCK_DGRAM);
  const auto address = std::find_if(addresses.begin(), addresses.end(),
                                    [](const SocketAddress& a) { return a.family() == AF_INET; });
  if (address == addresses.end()) throw std::runtime_error("no IPv4 address for DNS server " + server);

  // The id must be hard to guess, or an attacker could send a false answer in advance.
  const auto id = static_cast<std::uint16_t>(std::random_device{}());
  const Bytes query = encode_dns_query(id, name, type);
  const UniqueFd fd = udp_socket();
  udp_send(fd.get(), *address, query);

  // Strangers and late answers to earlier questions are ignored, and do not extend the wait.
  const Clock::time_point deadline = Clock::now() + timeout;
  // TODO 8: until `deadline`, receive datagrams, each time waiting only for the time that is left.
  //   Skip those that do not come from `*address` or do not answer `query`.
  //   Return the first right one, parsed. Return nullopt when the time is over.
  (void)deadline;
  throw std::logic_error("TODO 8: wait for the answer");
}

}  // namespace nk
