// Finding devices on the local network. The format and the rules are in lab.md.
//
//   Question:                u16 magic 0x4E44 ("ND") | u8 version = 1 | u8 kind = 1 | u32 id
//   Answer, Announcement:    the same with kind 2 or 3, then
//                            u16 service port | u8 name length | name
#pragma once
#include <netinet/in.h>

#include <chrono>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "nk/address.hpp"
#include "nk/bytes.hpp"
#include "nk/udp.hpp"

inline constexpr std::uint16_t discovery_magic = 0x4E44;
inline constexpr std::uint8_t discovery_version = 1;
inline constexpr std::size_t max_name_length = 32;
inline constexpr std::size_t max_devices = 100;   // somebody could invent devices without end

inline const std::string discovery_group = "239.255.42.42";
inline constexpr std::uint16_t question_port = 7011;       // responders listen here
inline constexpr std::uint16_t announcement_port = 7012;   // whoever wants to hear about new devices

enum class DiscoveryKind : std::uint8_t { Question = 1, Answer, Announcement };

struct DiscoveryMessage {
  DiscoveryKind kind;
  std::uint32_t id;                 // an answer repeats the id of its question
  std::uint16_t service_port = 0;   // 0 = offers no service; this and the name are not used in a question
  std::string name{};
};

// Given. 1 to 32 letters, digits and '-'. Names are printed on somebody's screen, and other
// characters could change colours, move the cursor or imitate a second line of output.
inline bool valid_name(std::string_view name) {
  if (name.empty() || name.size() > max_name_length) return false;
  for (const char c : name) {
    const bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    const bool digit = c >= '0' && c <= '9';
    if (!letter && !digit && c != '-') return false;
  }
  return true;
}

inline nk::Bytes encode_discovery(const DiscoveryMessage& message) {
  nk::ByteWriter writer;
  writer.u16(discovery_magic)
      .u8(discovery_version)
      .u8(static_cast<std::uint8_t>(message.kind))
      .u32(message.id);
  if (message.kind != DiscoveryKind::Question) {
    // A bad name here comes from our own program and not from the network, so no ParseError.
    if (!valid_name(message.name)) throw std::invalid_argument("not a device name: " + message.name);
    writer.u16(message.service_port)
        .u8(static_cast<std::uint8_t>(message.name.size()))
        .text(message.name);
  }
  return writer.take();
}

// Takes exactly one datagram. Throws ParseError for anything that is not in the format.
inline DiscoveryMessage parse_discovery(nk::ByteView datagram) {
  nk::ByteReader reader(datagram);
  if (reader.u16() != discovery_magic) throw nk::ParseError("discovery: bad magic");
  if (reader.u8() != discovery_version) throw nk::ParseError("discovery: unknown version");
  const std::uint8_t kind = reader.u8();
  if (kind < 1 || kind > 3) throw nk::ParseError("discovery: unknown kind");

  DiscoveryMessage message{static_cast<DiscoveryKind>(kind), reader.u32(), 0, ""};
  if (message.kind != DiscoveryKind::Question) {
    message.service_port = reader.u16();
    message.name = nk::to_text(reader.bytes(reader.u8()));
    if (!valid_name(message.name)) throw nk::ParseError("discovery: bad name");
  }
  // The datagram is the message, so nothing may be left over.
  if (reader.remaining() != 0) throw nk::ParseError("discovery: too long");
  return message;
}

// What does a responder send back? nullopt = nothing. Never throws because of the datagram:
// a stranger's rubbish must not stop the device.
inline std::optional<nk::Bytes> answer_to(nk::ByteView datagram, const std::string& name,
                                          std::uint16_t service_port) {
  try {
    const DiscoveryMessage question = parse_discovery(datagram);
    if (question.kind != DiscoveryKind::Question) return std::nullopt;
    return encode_discovery({DiscoveryKind::Answer, question.id, service_port, name});
  } catch (const nk::ParseError&) {
    return std::nullopt;
  }
}

struct FoundDevice {
  std::string name;
  nk::SocketAddress service;   // where the device's service listens
};

// Given. The same machine, another port.
inline nk::SocketAddress with_port(nk::SocketAddress address, std::uint16_t port) {
  reinterpret_cast<sockaddr_in*>(&address.storage)->sin_port = htons(port);
  return address;
}

// Asks "who is there?" `rounds` times and collects answers for `wait` after each question.
// We cannot know how many devices exist, so every round is played to its end.
inline std::vector<FoundDevice> find_devices(int fd, const nk::SocketAddress& to, std::uint32_t id,
                                             int rounds = 3,
                                             std::chrono::milliseconds wait = std::chrono::milliseconds(300)) {
  using Clock = std::chrono::steady_clock;
  std::vector<FoundDevice> found;
  const auto known = [&found](const nk::SocketAddress& service) {
    for (const FoundDevice& device : found) {
      if (device.service.to_string() == service.to_string()) return true;
    }
    return false;
  };

  // The id stays the same in all rounds, so a slow answer to round 1 still counts in round 2.
  const nk::Bytes question = encode_discovery({DiscoveryKind::Question, id});
  for (int round = 0; round < rounds; ++round) {
    nk::udp_send(fd, to, question);
    const Clock::time_point deadline = Clock::now() + wait;
    while (true) {
      const auto left = std::chrono::ceil<std::chrono::milliseconds>(deadline - Clock::now());
      if (left.count() <= 0) break;   // without this, a flood of datagrams keeps us here for ever
      const auto datagram = nk::udp_receive(fd, left);
      if (!datagram) break;
      try {
        const DiscoveryMessage message = parse_discovery(datagram->data);
        if (message.kind != DiscoveryKind::Answer || message.id != id) continue;
        const nk::SocketAddress service = with_port(datagram->from, message.service_port);
        if (!known(service) && found.size() < max_devices) {
          found.push_back({message.name, service});
        }
      } catch (const nk::ParseError&) {
        // Somebody else's datagram, or a damaged one. Go on listening.
      }
    }
  }
  return found;
}
