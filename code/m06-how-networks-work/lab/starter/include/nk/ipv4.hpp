// M06 — IPv4 addresses and subnets as plain numbers.
#pragma once
#include <compare>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace nk {

namespace detail {

// Reads a decimal number from the front of `text` and removes it. Strict on purpose: "010" is
// refused because some programs read it as octal 8, and an address that two programs
// understand differently is a security hole.
inline std::optional<std::uint32_t> take_number(std::string_view& text, std::uint32_t max) {
  // TODO 1: collect digits from the front of `text` until something else comes.
  //   - nullopt if there is no digit, if the value is above `max`, or if a number of more
  //     than one digit starts with '0'
  //   - on success remove exactly the digits you used from `text`, and return the value
  (void)text;
  (void)max;
  throw std::logic_error("TODO 1: take_number");
}

}  // namespace detail

// The address as a 32-bit number in HOST order: 192.168.1.10 is 0xC0A8010A on every CPU.
// Convert to network order (htonl, or ByteWriter::u32) only when it goes into a packet.
struct Ipv4Addr {
  std::uint32_t value = 0;

  static std::optional<Ipv4Addr> parse(std::string_view text) {
    // TODO 2: four numbers of 0..255 with a dot between them, and nothing after the last one.
    //   Use detail::take_number. The first number ends up in the highest 8 bits.
    (void)text;
    throw std::logic_error("TODO 2: Ipv4Addr::parse");
  }

  std::string to_string() const {
    // TODO 3: the reverse of parse: "192.168.1.10" for 0xC0A8010A.
    throw std::logic_error("TODO 3: Ipv4Addr::to_string");
  }

  auto operator<=>(const Ipv4Addr&) const = default;
};

// A subnet such as 192.168.1.0/24: the first `prefix` bits are the same for every member.
struct Cidr {
  Ipv4Addr network;
  unsigned prefix = 0;

  static std::optional<Cidr> parse(std::string_view text) {
    // TODO 5: an address, a '/', a prefix of 0..32, and nothing after it.
    //   Switch the host bits off before you return: "192.168.1.77/24" names the network
    //   192.168.1.0/24.
    (void)text;
    throw std::logic_error("TODO 5: Cidr::parse");
  }

  std::uint32_t mask() const {
    // TODO 4: `prefix` ones followed by zeros. Mind /0: a shift by 32 is undefined behaviour.
    throw std::logic_error("TODO 4: Cidr::mask");
  }

  bool contains(Ipv4Addr address) const {
    // TODO 6: true if `address` has the same network bits as `network`.
    (void)address;
    throw std::logic_error("TODO 6: Cidr::contains");
  }

  // The last address of the network: every host bit is 1.
  Ipv4Addr broadcast() const {
    // TODO 7
    throw std::logic_error("TODO 7: Cidr::broadcast");
  }

  // Normally the first address (the network) and the last (broadcast) cannot be given to a
  // host. The exceptions: /31 is a link between exactly two hosts, /32 is one single host.
  std::uint64_t usable_hosts() const {
    // TODO 8: count in 64 bits, because a /0 holds 2^32 addresses.
    throw std::logic_error("TODO 8: Cidr::usable_hosts");
  }

  std::string to_string() const { return network.to_string() + '/' + std::to_string(prefix); }
};

}  // namespace nk
