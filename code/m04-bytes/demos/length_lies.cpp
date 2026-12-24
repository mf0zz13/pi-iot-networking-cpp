// Lesson 5 — a message that says how long its text is, and a message that lies about it.
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

// Layout: 1 byte length, then that many characters.
std::string read_name(std::span<const std::uint8_t> message) {
  std::size_t position = 0;

  if (message.size() - position < 1) throw std::runtime_error("no length byte");
  const std::size_t length = message[position];
  position += 1;

  const std::size_t remaining = message.size() - position;
  if (length > remaining) {
    throw std::runtime_error("says " + std::to_string(length) + " bytes, but only " +
                             std::to_string(remaining) + " are left");
  }
  const std::span<const std::uint8_t> text = message.subspan(position, length);
  return std::string(text.begin(), text.end());
}

void attempt(const char* label, const std::vector<std::uint8_t>& message) {
  try {
    const std::string name = read_name(message);
    std::cout << label << "name = \"" << name << "\"\n";
  } catch (const std::runtime_error& problem) {
    std::cout << label << "rejected: " << problem.what() << "\n";
  }
}

int main() {
  attempt("honest   ", {0x05, 'p', 'o', 'r', 'c', 'h'});
  attempt("cut off  ", {0x05, 'p', 'o'});
  attempt("lying    ", {0xFF, 'p', 'o', 'r', 'c', 'h'});
  attempt("empty    ", {});

  // Two ways to write the check, with a length so large that the sum wraps round.
  const std::size_t size = 6;
  const std::size_t position = 1;
  const std::size_t length = static_cast<std::size_t>(-1);   // the largest size_t there is
  std::cout << std::boolalpha;
  std::cout << "\nposition + length:              " << position + length << "\n";
  std::cout << "position + length > size:       " << (position + length > size) << "\n";
  std::cout << "length > size - position:       " << (length > size - position) << "\n";
}
