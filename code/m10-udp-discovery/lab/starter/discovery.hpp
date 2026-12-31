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
  // TODO 5: write the 8 bytes that every kind has: magic, version, kind, id. A question ends here,
  //         and nobody looks at its name or port. For the other kinds, first check the name with
  //         valid_name() and throw std::invalid_argument if it is bad: that would be a mistake in
  //         our own program and not in data from the network. Then add port, name length and name.
  (void)message;   // delete this line
  throw std::logic_error("TODO 5: encode_discovery");
}

// Takes exactly one datagram. Throws ParseError for anything that is not in the format.
inline DiscoveryMessage parse_discovery(nk::ByteView datagram) {
  // TODO 6: read the fields with a ByteReader, in the order of the format. Check each one as
  //         soon as you have it: magic, version, kind 1 to 3, valid_name(). At the end nothing
  //         may be left over. ByteReader itself throws ParseError if the datagram is too short.
  (void)datagram;   // delete this line
  throw std::logic_error("TODO 6: parse_discovery");
}

// What does a responder send back? nullopt = nothing. Never throws because of the datagram:
// a stranger's rubbish must not stop the device.
inline std::optional<nk::Bytes> answer_to(nk::ByteView datagram, const std::string& name,
                                          std::uint16_t service_port) {
  // TODO 7: parse the datagram. Answer only a Question, with the kind Answer and the id of the
  //         question. Return nullopt for other kinds and when parse_discovery throws ParseError.
  (void)datagram, (void)name, (void)service_port;   // delete this line
  throw std::logic_error("TODO 7: answer_to");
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
  std::vector<FoundDevice> found;
  const auto known = [&found](const nk::SocketAddress& service) {
    for (const FoundDevice& device : found) {
      if (device.service.to_string() == service.to_string()) return true;
    }
    return false;
  };

  // TODO 8: play `rounds` rounds. In each round:
  //   - send the question to `to`, with the SAME id in every round, so that a slow answer to
  //     round 1 still counts in round 2
  //   - calculate one end time, steady_clock::now() + wait, and receive until it has passed
  //   - ignore whatever does not parse, is not an Answer, or carries another id
  //   - the service is at the SENDER's address (datagram->from) with the port from the message:
  //     see with_port(). Add it, unless it is known() or max_devices are found already
  //   - port 0 ("offers no service") is no reason to skip a device: list it like the others
  (void)fd, (void)to, (void)id, (void)rounds, (void)wait, (void)known;   // delete this line
  throw std::logic_error("TODO 8: find_devices");
}
