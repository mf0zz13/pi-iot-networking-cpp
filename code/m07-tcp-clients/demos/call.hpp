// One function that calls a program at an IPv4 address and a port. Most demos that call somebody use it.
#pragma once
#include <arpa/inet.h>   // htons(), htonl()
#include <netinet/in.h>  // sockaddr_in
#include <sys/socket.h>  // socket(), connect()

#include <charconv>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>

#include "nk/error.hpp"
#include "nk/ipv4.hpp"
#include "nk/unique_fd.hpp"

// The whole text must be a number in this range.
inline int parse_number(std::string_view text, int lowest, int highest) {
  int value = 0;
  const char* const end = text.data() + text.size();
  const auto [stopped_at, error] = std::from_chars(text.data(), end, value);
  if (error != std::errc{} || stopped_at != end || value < lowest || value > highest) {
    throw std::invalid_argument("\"" + std::string(text) + "\" is not a number from " +
                                std::to_string(lowest) + " to " + std::to_string(highest));
  }
  return value;
}

inline nk::UniqueFd call(const std::string& ip, const std::string& port) {
  const auto address = nk::Ipv4Addr::parse(ip);
  if (!address) throw std::invalid_argument("\"" + ip + "\" is not an IPv4 address");

  // 1. Whom to call, in the form that the kernel wants.
  sockaddr_in peer{};
  peer.sin_family = AF_INET;
  peer.sin_port = htons(static_cast<std::uint16_t>(parse_number(port, 1, 65535)));
  peer.sin_addr.s_addr = htonl(address->value);

  // 2. A socket is a file descriptor, so UniqueFd can own it.
  nk::UniqueFd fd(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!fd) nk::throw_errno("socket");

  // 3. Call. This waits until the other machine has answered.
  const std::string what = "connect to " + ip + ":" + port;   // before the call: it may change errno
  if (::connect(fd.get(), reinterpret_cast<const sockaddr*>(&peer), sizeof peer) != 0) {
    nk::throw_errno(what);
  }
  return fd;
}
