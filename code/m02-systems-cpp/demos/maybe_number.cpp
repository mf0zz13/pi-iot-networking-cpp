// A result that may be missing, and a number that says how large it can be.
//   maybe_number TEXT...
#include <charconv>
#include <cstdint>
#include <iostream>
#include <optional>
#include <string_view>

// The whole text must be one number that fits into 32 bits. Otherwise: nothing.
std::optional<std::int32_t> parse_number(std::string_view text) {
  std::int32_t value = 0;
  const char* end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, value);
  if (result.ec != std::errc{} || result.ptr != end) return std::nullopt;
  return value;
}

int main(int argc, char** argv) {
  for (int i = 1; i < argc; ++i) {
    const std::optional<std::int32_t> number = parse_number(argv[i]);
    std::cout << "'" << argv[i] << "': ";
    if (number) {
      std::cout << "the number " << *number << "\n";
    } else {
      std::cout << "nothing\n";
    }
  }
  const char c = static_cast<char>(200);
  std::cout << "the byte 200, kept in a char, is " << static_cast<int>(c) << " here\n";
  return 0;
}
