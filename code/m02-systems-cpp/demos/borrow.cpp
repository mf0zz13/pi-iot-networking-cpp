// Functions that look at somebody else's memory without owning it or copying it.
//   borrow < FILE     shows the text in FILE without the spaces around it
#include <unistd.h>
#include <array>
#include <cerrno>
#include <iostream>
#include <span>
#include <string_view>
#include <system_error>

// Fills `into` from fd. Borrows both: it closes nothing and frees nothing.
std::size_t read_some(int fd, std::span<char> into) {
  const ssize_t got = read(fd, into.data(), into.size());
  if (got < 0) throw std::system_error(errno, std::generic_category(), "read");
  return static_cast<std::size_t>(got);
}

// Accepts an array, a vector or a part of either. const: it may look but not write.
int count_newlines(std::span<const char> characters) {
  int count = 0;
  for (const char c : characters) {
    if (c == '\n') ++count;
  }
  return count;
}

// Moves the two ends of the view inwards. No character is copied or changed.
std::string_view trim(std::string_view text) {
  while (!text.empty() && (text.front() == ' ' || text.front() == '\n')) text.remove_prefix(1);
  while (!text.empty() && (text.back() == ' ' || text.back() == '\n')) text.remove_suffix(1);
  return text;
}

int main() {
  try {
    std::array<char, 64> buffer{};                 // main owns these 64 characters
    const std::size_t got = read_some(0, buffer);  // descriptor 0 belongs to whoever started us
    const std::span<const char> filled = std::span(buffer).first(got);  // the real part
    std::cout << got << " bytes, " << count_newlines(filled) << " newline(s)\n";

    const std::string_view text(filled.data(), filled.size());
    const std::string_view trimmed = trim(text);
    std::cout << "text:    " << text.size() << " characters\n";
    std::cout << "trimmed: " << trimmed.size() << " characters: '" << trimmed << "'\n";
  } catch (const std::system_error& e) {
    std::cerr << "borrow: " << e.what() << "\n";
    return 1;
  }
  return 0;
}
