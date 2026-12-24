// Real frames, recorded in the practice network of module 06, so the tests need no privileges.
//   Pi 192.168.1.50 (dc:a6:32:4b:07:1e)   laptop 192.168.1.23 (a4:c3:f0:5d:88:21)
#pragma once
#include <string>
#include <string_view>

#include "nk/bytes.hpp"

namespace frames {

inline nk::Bytes hex(std::string_view text) {
  auto digit = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
  nk::Bytes out;
  for (std::size_t i = 0; i + 1 < text.size(); i += 2)
    out.push_back(static_cast<std::uint8_t>(digit(text[i]) << 4 | digit(text[i + 1])));
  return out;
}

inline const nk::Bytes arp_request = hex(
    "ffffffffffffa4c3f05d88210806" "0001080006040001a4c3f05d8821c0a80117000000000000c0a80132");
inline const nk::Bytes echo_request = hex(
    "dca6324b071ea4c3f05d88210800" "450000547e9f400040013870c0a80117c0a80132"
    "0800838c290f0001" "27162d6b000000002e0f0a0000000000101112131415161718191a1b1c1d1e1f"
    "202122232425262728292a2b2c2d2e2f3031323334353637");
inline const nk::Bytes tcp_syn = hex(
    "a4c3f05d8821dca6324b071e0800" "4500003ccf6440004006e7bdc0a80132c0a80117"
    "9b542328ad1b14cd00000000a002faf083c80000" "020405b40402080ad99b94e4000000000103030a");
inline const nk::Bytes tcp_data = hex(   // carries "temp=21.50\n"
    "a4c3f05d8821dca6324b071e0800" "4500003fcf6640004006e7b8c0a80132c0a80117"
    "9b542328ad1b14ce6fa800dc8018003f83cb0000" "0101080ad99b94e76d7a25b8" "74656d703d32312e35300a");
inline const nk::Bytes udp_hi = hex(     // carries "hi\n"
    "a4c3f05d8821dca6324b071e0800" "4500001f3c61400040117ad3c0a80132c0a80117" "cdd62329000b83b6" "68690a");
inline const nk::Bytes unreachable = hex(
    "a4c3f05d8821dca6324b071e0800" "45c0003af9c500004001fca3c0a80132c0a80117" "030359a100000000"
    "4500001e35c5400040118170c0a80117c0a801328823270f000a83b57069");

// The parts of a frame without the Ethernet header, and without the IPv4 header.
inline nk::Bytes from_ip(const nk::Bytes& frame) { return {frame.begin() + 14, frame.end()}; }
inline nk::Bytes from_transport(const nk::Bytes& frame) { return {frame.begin() + 34, frame.end()}; }

// The same bytes with one of them changed.
inline nk::Bytes with(nk::Bytes data, std::size_t position, std::uint8_t value) {
  data.at(position) = value;
  return data;
}

}  // namespace frames
