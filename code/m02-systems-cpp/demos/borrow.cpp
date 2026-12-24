// Functions that look at somebody else's memory without owning it or copying it.
//   borrow < FILE     prints the number stored in FILE
#include <unistd.h>
#include <array>
#include <cerrno>
#include <charconv>
#include <cstdint>
#include <iostream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>

// Fills `into` from fd. Borrows both: it closes nothing and frees nothing.
std::size_t read_some(int fd, std::span<std::uint8_t> into) {
  const ssize_t got = read(fd, into.data(), into.size());
  if (got < 0) throw std::system_error(errno, std::generic_category(), "read");
  return static_cast<std::size_t>(got);
}

// Works for an array, a vector or part of either. const: it may look but not write.
int count_newlines(std::span<const std::uint8_t> bytes) {
  int count = 0;
  for (const std::uint8_t b : bytes) {
    if (b == '\n') ++count;
  }
  return count;
}

// Moves the two ends of the view inwards. No character is copied or changed.
std::string_view trim(std::string_view text) {
  while (!text.empty() && (text.front() == ' ' || text.front() == '\n')) text.remove_prefix(1);
  while (!text.empty() && (text.back() == ' ' || text.back() == '\n')) text.remove_suffix(1);
  return text;
}

// The whole text must be one number that fits in 32 bits. Otherwise: nothing.
std::optional<std::int32_t> parse_number(std::string_view text) {
  std::int32_t value = 0;
  const char* end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, value);
  if (result.ec != std::errc{} || result.ptr != end) return std::nullopt;
  return value;
}

int run() {
  std::array<std::uint8_t, 64> buffer{};  // run() owns these 64 bytes
  const std::size_t got = read_some(0, buffer);  // descriptor 0 belongs to whoever started us
  const std::span<const std::uint8_t> filled = std::span(buffer).first(got);  // the used part
  std::cout << got << " bytes, " << count_newlines(filled) << " newline(s)\n";

  const std::string text(filled.begin(), filled.end());  // an owning copy, as characters
  const std::string_view trimmed = trim(text);           // a view into that copy
  const std::optional<std::int32_t> number = parse_number(trimmed);
  if (!number) {
    std::cout << "not a number: '" << trimmed << "'\n";
    return 1;
  }
  std::cout << "number: " << *number << "\n";
  return 0;
}

int main() {
  try {
    return run();
  } catch (const std::system_error& e) {
    std::cerr << "borrow: " << e.what() << "\n";
    return 1;
  }
}
