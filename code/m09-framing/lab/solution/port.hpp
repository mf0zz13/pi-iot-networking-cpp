// GIVEN. Reads a port number from the command line. The whole text must be a number from 0 to 65535.
#pragma once
#include <charconv>
#include <cstdint>
#include <optional>
#include <string_view>

inline std::optional<std::uint16_t> parse_port(std::string_view text) {
  std::uint16_t port = 0;   // from_chars refuses what does not fit, such as 70000
  const char* const end = text.data() + text.size();
  const auto [stopped_at, error] = std::from_chars(text.data(), end, port);
  if (error != std::errc{} || stopped_at != end) return std::nullopt;
  return port;
}
