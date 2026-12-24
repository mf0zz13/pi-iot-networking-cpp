// Reads a JSON list of whole numbers, such as [3, 17,42], with one position that only moves
// forward. Each function consumes the piece it is named after, or throws.
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#include "nk/bytes.hpp"

class ListReader {
 public:
  explicit ListReader(std::string_view text) : text_(text) {}

  std::vector<int> list() {
    std::vector<int> result;
    skip_space();
    expect('[');
    skip_space();
    if (!accept(']')) {            // not the empty list, so there is at least one number
      do {
        skip_space();
        result.push_back(number());
        skip_space();
      } while (accept(','));       // a comma promises another number
      expect(']');
    }
    skip_space();
    if (position_ != text_.size()) fail("extra text after the list");
    return result;
  }

 private:
  [[noreturn]] void fail(const std::string& problem) const {
    throw nk::ParseError(problem + " at position " + std::to_string(position_));
  }
  char peek() const { return position_ < text_.size() ? text_[position_] : '\0'; }
  bool accept(char wanted) {       // optional: consume it if it is there
    if (peek() != wanted) return false;
    ++position_;
    return true;
  }
  void expect(char wanted) {       // required
    if (!accept(wanted)) fail(std::string("expected '") + wanted + "'");
  }
  void skip_space() {
    while (accept(' ')) {}
  }
  int number() {
    int value = 0;
    int digits = 0;
    while (peek() >= '0' && peek() <= '9') {
      if (++digits > 6) fail("number too long");
      value = value * 10 + (text_[position_++] - '0');
    }
    if (digits == 0) fail("expected a number");
    return value;
  }

  std::string_view text_;
  std::size_t position_ = 0;
};

int main() {
  for (const char* text : {"[3, 17,42]", " [ ] ", "[3, 17", "[3, ]", "[3 17]", "[3] 17", "3"}) {
    std::cout << text << "\n    ";
    try {
      const std::vector<int> numbers = ListReader(text).list();
      std::cout << numbers.size() << " numbers:";
      for (const int n : numbers) std::cout << " " << n;
      std::cout << "\n";
    } catch (const nk::ParseError& problem) {
      std::cout << problem.what() << "\n";
    }
  }
}
