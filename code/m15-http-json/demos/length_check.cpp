// What two standard functions make of a hostile Content-Length.
#include <charconv>
#include <cstddef>
#include <iomanip>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

constexpr std::size_t max_body = 1024 * 1024;

std::string trusting(const std::string& text) {
  try {
    return std::to_string(std::stoul(text));
  } catch (const std::exception&) {
    return "refused";
  }
}

// Digits from the first character to the last, and a value that fits.
std::optional<std::size_t> strict(std::string_view text) {
  std::size_t value = 0;
  const char* const end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, value);
  if (result.ec != std::errc{} || result.ptr != end) return std::nullopt;
  return value;
}

int main() {
  std::cout << std::left << std::setw(28) << "Content-Length" << std::setw(22) << "std::stoul"
            << "our check\n";
  for (const std::string text : {"18", "0", "-1", "+5", " 5", "5x", "5, 5", "",
                                 "99999999999999999999999", "2000000"}) {
    const auto size = strict(text);
    std::string verdict = "refused";
    if (size) verdict = *size > max_body ? "too long" : std::to_string(*size);
    std::cout << std::setw(28) << '"' + text + '"' << std::setw(22) << trusting(text) << verdict << "\n";
  }
}
