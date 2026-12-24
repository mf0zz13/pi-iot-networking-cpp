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
  if (name.size() > 253) throw ParseError("DNS name too long");
  while (true) {
    const std::size_t dot = name.find('.');
    const std::string_view label = name.substr(0, dot);
    // 63 is a hard limit: length bytes from 64 upwards have another meaning (see read_dns_name).
    if (label.empty() || label.size() > 63) throw ParseError("bad label in DNS name");
    out.u8(static_cast<std::uint8_t>(label.size())).text(label);
    if (dot == std::string_view::npos) break;
    name.remove_prefix(dot + 1);
  }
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
      const std::size_t target = static_cast<std::size_t>(length & 0x3F) << 8 | source->u8();
      // A hostile message can contain pointers that go round in a circle. Honest ones refer to
      // something earlier. Insisting that every jump goes further back means it must end.
      if (target >= chunk_start) throw ParseError("DNS: compression pointer does not go back");
      chunk_start = target;
      elsewhere = ByteReader(message);
      elsewhere.bytes(target);                // skip to the target
      source = &elsewhere;
      continue;
    }
    if (length > 63) throw ParseError("DNS: bad label type");

    wire_size += 1u + length;
    if (wire_size > 255) throw ParseError("DNS: name too long");
    if (!name.empty()) name += '.';
    for (const std::uint8_t c : source->bytes(length)) {
      // Names get printed in logs and terminals, so do not let control characters through.
      // A dot inside a label would look like a label boundary.
      name += (c > 0x20 && c < 0x7F && c != '.') ? static_cast<char>(c) : '?';
    }
  }
  return name.empty() ? "." : name;
}

// Turns the data of one record into text. The reader stands at the start of the data.
inline std::string read_dns_value(ByteView message, ByteReader& reader, std::uint16_t type,
                                  std::size_t length) {
  if (type == static_cast<std::uint16_t>(DnsType::CNAME)) return read_dns_name(message, reader);

  const ByteView data = reader.bytes(length);
  if (type == static_cast<std::uint16_t>(DnsType::A)) {
    if (length != 4) throw ParseError("DNS: an A record must have 4 bytes");
    return Ipv4Addr{ByteReader(data).u32()}.to_string();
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
    std::string text;
    ByteReader pieces(data);
    while (pieces.remaining() > 0) text += to_text(pieces.bytes(pieces.u8()));
    return text;
  }
  return '(' + std::to_string(length) + " bytes)";
}

}  // namespace detail

inline DnsResponse parse_dns_response(ByteView message) {
  ByteReader reader(message);
  DnsResponse response{};
  response.id = reader.u16();
  const std::uint16_t flags = reader.u16();
  if ((flags & 0x8000) == 0) throw ParseError("DNS: this is a query, not a response");
  response.truncated = (flags & 0x0200) != 0;
  response.rcode = flags & 0x000F;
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
    DnsRecord record;
    record.name = detail::read_dns_name(message, reader);
    record.type = reader.u16();
    reader.u16();   // class
    record.ttl = reader.u32();
    const std::size_t length = reader.u16();
    const std::size_t start = reader.position();
    record.value = detail::read_dns_value(message, reader, record.type, length);
    if (reader.position() - start != length) throw ParseError("DNS: wrong record length");
    response.answers.push_back(std::move(record));
  }
  return response;
}

namespace detail {

// Anybody can send us a datagram that claims to be the answer. Accept it only if the id and
// the question are ours. Servers may change upper and lower case in the name.
inline bool answers_dns_query(ByteView query, ByteView reply) {
  const auto lower = [](int c) { return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c; };
  const auto same = [&](std::uint8_t a, std::uint8_t b) { return lower(a) == lower(b); };
  if (reply.size() < query.size()) return false;
  const ByteView question = query.subspan(dns_header_size);
  return reply[0] == query[0] && reply[1] == query[1] &&
         std::equal(question.begin(), question.end(), reply.begin() + dns_header_size, same);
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
  while (Clock::now() < deadline) {
    const auto left = std::chrono::ceil<std::chrono::milliseconds>(deadline - Clock::now());
    const auto reply = udp_receive(fd.get(), left);
    if (!reply) break;
    if (reply->from.to_string() != address->to_string()) continue;
    if (!detail::answers_dns_query(query, reply->data)) continue;
    return parse_dns_response(reply->data);
  }
  return std::nullopt;
}

}  // namespace nk
