// One function that opens a door for visitors: the calls of lesson 1 in one piece.
#pragma once
#include <arpa/inet.h>   // htons(), htonl()
#include <netinet/in.h>  // sockaddr_in
#include <sys/socket.h>  // socket(), bind(), listen()

#include <charconv>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>

#include "nk/error.hpp"
#include "nk/ipv4.hpp"
#include "nk/unique_fd.hpp"

// The whole text must be a number in this range. (From module 07.)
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

inline nk::UniqueFd open_door(const std::string& ip, const std::string& port, int backlog = 64) {
  const auto address = nk::Ipv4Addr::parse(ip);
  if (!address) throw std::invalid_argument("\"" + ip + "\" is not an IPv4 address");
  sockaddr_in mine{};
  mine.sin_family = AF_INET;
  mine.sin_port = htons(static_cast<std::uint16_t>(parse_number(port, 0, 65535)));
  mine.sin_addr.s_addr = htonl(address->value);

  nk::UniqueFd fd(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!fd) nk::throw_errno("socket");
  const int on = 1;   // lesson 9 explains this option. Until then it saves you a minute of waiting
  if (::setsockopt(fd.get(), SOL_SOCKET, SO_REUSEADDR, &on, sizeof on) != 0) {
    nk::throw_errno("SO_REUSEADDR");
  }
  const std::string what = "bind " + ip + ":" + port;   // before the call: it may change errno
  if (::bind(fd.get(), reinterpret_cast<const sockaddr*>(&mine), sizeof mine) != 0) {
    nk::throw_errno(what);
  }
  if (::listen(fd.get(), backlog) != 0) nk::throw_errno("listen");
  return fd;
}
