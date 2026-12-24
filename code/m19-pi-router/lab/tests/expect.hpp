// Small helpers for the tests of module 19.
#pragma once
#include <nktest.hpp>

#include <optional>
#include <string>
#include <string_view>

#include "nk/bytes.hpp"
#include "nk/ipv4.hpp"
#include "nk/packet.hpp"

inline void expect(bool ok, const std::string& what_is_wrong) {
  if (!ok) throw nktest::Failure{what_is_wrong};
}

template <class T> std::string show(const std::optional<T>& value) {
  return value ? std::to_string(*value) : "nullopt";
}

inline nk::Ipv4Addr ip(std::string_view text) { return nk::Ipv4Addr::parse(text).value(); }
inline nk::Cidr net(std::string_view text) { return nk::Cidr::parse(text).value(); }
inline nk::MacAddr mac(std::string_view text) { return nk::MacAddr::parse(text).value(); }

// A healthy IPv4 packet with 3 bytes of data. `options` must be a multiple of 4.
inline nk::Bytes ipv4_packet(std::uint8_t ttl, std::string_view to, std::uint8_t protocol = 17,
                             std::uint32_t from = 0x0A010002, std::size_t options = 0) {
  const std::size_t header = 20 + options;
  nk::Bytes p = nk::ByteWriter()
                    .u8(static_cast<std::uint8_t>(0x40 | header / 4)).u8(0)
                    .u16(static_cast<std::uint16_t>(header + 3)).u32(0).u8(ttl).u8(protocol).u16(0)
                    .u32(from).u32(ip(to).value).bytes(nk::Bytes(options, 1)).text("abc").take();
  const std::uint16_t sum = nk::internet_checksum(nk::ByteView(p).first(header));
  p[10] = static_cast<std::uint8_t>(sum >> 8);
  p[11] = static_cast<std::uint8_t>(sum & 0xFF);
  return p;
}
