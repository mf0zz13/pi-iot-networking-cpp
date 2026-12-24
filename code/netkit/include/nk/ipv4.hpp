// M06 — IPv4 addresses and subnets as plain numbers.
#pragma once
#include <compare>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace nk {

namespace detail {

// Reads a decimal number from the front of `text` and removes it. Strict on purpose: "010" is
// refused because some programs read it as octal 8, and an address that two programs
// understand differently is a security hole.
inline std::optional<std::uint32_t> take_number(std::string_view& text, std::uint32_t max) {
  std::uint32_t value = 0;
  std::size_t digits = 0;
  while (digits < text.size() && text[digits] >= '0' && text[digits] <= '9') {
    value = value * 10 + static_cast<std::uint32_t>(text[digits] - '0');
    if (value > max) return std::nullopt;   // checked every round, so value cannot overflow
    ++digits;
  }
  if (digits == 0 || (digits > 1 && text[0] == '0')) return std::nullopt;
  text.remove_prefix(digits);
  return value;
}

}  // namespace detail

// The address as a 32-bit number in HOST order: 192.168.1.10 is 0xC0A8010A on every CPU.
// Convert to network order (htonl, or ByteWriter::u32) only when it goes into a packet.
struct Ipv4Addr {
  std::uint32_t value = 0;

  static std::optional<Ipv4Addr> parse(std::string_view text) {
    std::uint32_t value = 0;
    for (int part = 0; part < 4; ++part) {
      if (part > 0) {
        if (!text.starts_with('.')) return std::nullopt;
        text.remove_prefix(1);
      }
      const auto number = detail::take_number(text, 255);
      if (!number) return std::nullopt;
      value = value << 8 | *number;
    }
    if (!text.empty()) return std::nullopt;   // something was left over, as in "1.2.3.4x"
    return Ipv4Addr{value};
  }

  std::string to_string() const {
    return std::to_string(value >> 24) + '.' + std::to_string(value >> 16 & 0xFF) + '.' +
           std::to_string(value >> 8 & 0xFF) + '.' + std::to_string(value & 0xFF);
  }

  auto operator<=>(const Ipv4Addr&) const = default;
};

// A subnet such as 192.168.1.0/24: the first `prefix` bits are the same for every member.
struct Cidr {
  Ipv4Addr network;
  unsigned prefix = 0;

  static std::optional<Cidr> parse(std::string_view text) {
    const std::size_t slash = text.find('/');
    if (slash == std::string_view::npos) return std::nullopt;
    const auto address = Ipv4Addr::parse(text.substr(0, slash));
    std::string_view rest = text.substr(slash + 1);
    const auto prefix = detail::take_number(rest, 32);
    if (!address || !prefix || !rest.empty()) return std::nullopt;

    Cidr result{*address, *prefix};
    result.network.value &= result.mask();   // "192.168.1.77/24" names the network 192.168.1.0/24
    return result;
  }

  std::uint32_t mask() const {
    // Shifting a 32-bit number by 32 is undefined behaviour, so /0 needs its own case.
    return prefix == 0 ? 0 : ~std::uint32_t{0} << (32 - prefix);
  }

  bool contains(Ipv4Addr address) const {
    return (address.value & mask()) == (network.value & mask());
  }

  Ipv4Addr broadcast() const { return Ipv4Addr{network.value | ~mask()}; }

  // Normally the first address (the network) and the last (broadcast) cannot be given to a
  // host. The exceptions: /31 is a link between exactly two hosts, /32 is one single host.
  std::uint64_t usable_hosts() const {
    const std::uint64_t total = std::uint64_t{1} << (32 - prefix);   // 64 bits: /0 has 2^32
    return prefix >= 31 ? total : total - 2;
  }

  std::string to_string() const { return network.to_string() + '/' + std::to_string(prefix); }
};

}  // namespace nk
