// A small header-only library: from text to numbers.
#pragma once
#include <charconv>
#include <cstdint>
#include <optional>
#include <string_view>

namespace numbers {

// The text without the spaces and line ends around it. A view into the caller's text.
inline std::string_view trim(std::string_view text) {
  while (!text.empty() && (text.front() == ' ' || text.front() == '\n')) text.remove_prefix(1);
  while (!text.empty() && (text.back() == ' ' || text.back() == '\n')) text.remove_suffix(1);
  return text;
}

// The whole text must be one number that fits into 32 bits. Otherwise: nothing.
inline std::optional<std::int32_t> parse(std::string_view text) {
  std::int32_t value = 0;
  const char* end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, value);
  if (result.ec != std::errc{} || result.ptr != end) return std::nullopt;
  return value;
}

}  // namespace numbers
