// M15 — just enough JSON for telemetry and commands: one flat object.
#pragma once
#include <charconv>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>

#include "nk/bytes.hpp"

namespace nk {

// Makes text safe to put between the quotes of a JSON string. The quotes are not added. The text
// should be UTF-8; bytes above 127 are copied as they are.
inline std::string json_escape(std::string_view text) {
  std::string out;
  for (const char c : text) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        // char is signed on a PC and unsigned on the Pi. Convert it, or 'é' would count as a
        // control character on one of the two.
        if (const auto byte = static_cast<unsigned char>(c); byte < 0x20) {
          constexpr char hex[] = "0123456789abcdef";
          out += "\\u00";
          out += hex[byte >> 4];
          out += hex[byte & 0x0F];
        } else {
          out += c;
        }
    }
  }
  return out;
}

// Builds {"key":value,...} in the order of the add() calls:
//   JsonObject().add("metric", "temp").add("value", 21.5).str()
class JsonObject {
 public:
  JsonObject& add(std::string_view key, std::string_view value) {
    return add_raw(key, '"' + json_escape(value) + '"');
  }
  // Needed because C++ prefers to turn a const char* into a bool rather than a string_view.
  JsonObject& add(std::string_view key, const char* value) {
    return add(key, std::string_view(value));
  }
  JsonObject& add(std::string_view key, bool value) {
    return add_raw(key, value ? "true" : "false");
  }
  JsonObject& add(std::string_view key, std::integral auto value) {   // any integer type
    return add_raw(key, std::to_string(value));
  }
  JsonObject& add(std::string_view key, double value) {
    // JSON has no way to write "infinity" or "not a number".
    if (!std::isfinite(value)) return add_raw(key, "null");
    // to_chars writes the shortest text that reads back as the same number (21.5, not
    // 21.500000), and never a decimal comma, whatever the language settings of the system are.
    char text[32];
    const auto result = std::to_chars(text, text + sizeof text, value);
    return add_raw(key, std::string_view(text, result.ptr));
  }

  std::string str() const { return '{' + members_ + '}'; }

 private:
  JsonObject& add_raw(std::string_view key, std::string_view json) {
    if (!members_.empty()) members_ += ',';
    members_ += '"';
    members_ += json_escape(key);
    members_ += "\":";
    members_ += json;
    return *this;
  }

  std::string members_;
};

namespace detail {

// Reads the text from left to right with one position. Every function consumes exactly the
// piece that it is named after, or throws.
class FlatJsonParser {
 public:
  explicit FlatJsonParser(std::string_view text) : text_(text) {}

  std::map<std::string, std::string> object() {
    std::map<std::string, std::string> result;
    skip_space();
    expect('{');
    skip_space();
    if (peek() == '}') {
      ++position_;
    } else {
      do {
        skip_space();
        std::string key = string();
        skip_space();
        expect(':');
        skip_space();
        // Two programs that read the same text may disagree on which duplicate counts.
        // Refusing is safer than guessing.
        if (!result.emplace(key, value()).second) fail("duplicate key");
        skip_space();
      } while (accept(','));
      expect('}');
    }
    skip_space();
    if (position_ != text_.size()) fail("extra text after the object");
    return result;
  }

 private:
  [[noreturn]] void fail(const std::string& problem) const {
    throw ParseError("JSON: " + problem + " at position " + std::to_string(position_));
  }

  // The next character, or 0 at the end of the text.
  char peek() const { return position_ < text_.size() ? text_[position_] : '\0'; }

  bool accept(char wanted) {
    if (position_ >= text_.size() || text_[position_] != wanted) return false;
    ++position_;
    return true;
  }
  void expect(char wanted) {
    if (!accept(wanted)) fail(std::string("expected '") + wanted + '\'');
  }
  void skip_space() {
    while (accept(' ') || accept('\t') || accept('\n') || accept('\r')) {}
  }

  std::string value() {
    const char c = peek();
    if (c == '"') return string();
    if (c == '{' || c == '[') fail("nested values are not supported");
    if (c == '-' || is_digit(c)) return number();
    for (const std::string_view word : {"true", "false", "null"}) {
      if (text_.substr(position_, word.size()) == word) {
        position_ += word.size();
        return std::string(word);
      }
    }
    fail("expected a value");
  }

  static bool is_digit(char c) { return c >= '0' && c <= '9'; }
  void digits() {
    if (!is_digit(peek())) fail("expected a digit");
    while (is_digit(peek())) ++position_;
  }

  // Returns the number as it was written. The caller decides whether it wants an int or a double.
  std::string number() {
    const std::size_t start = position_;
    accept('-');
    if (!accept('0')) digits();   // a leading zero, as in 007, is not allowed
    if (accept('.')) digits();
    if (accept('e') || accept('E')) {
      if (!accept('+')) accept('-');
      digits();
    }
    return std::string(text_.substr(start, position_ - start));
  }

  std::string string() {
    expect('"');
    std::string out;
    while (true) {
      if (position_ >= text_.size()) fail("string without an end");
      const char c = text_[position_];
      if (static_cast<unsigned char>(c) < 0x20) fail("control character in a string");
      ++position_;
      if (c == '"') return out;
      if (c == '\\') escape(out);
      else out += c;
    }
  }

  void escape(std::string& out) {
    const char c = peek();
    ++position_;
    switch (c) {
      case '"': case '\\': case '/': out += c; break;
      case 'b': out += '\b'; break;
      case 'f': out += '\f'; break;
      case 'n': out += '\n'; break;
      case 'r': out += '\r'; break;
      case 't': out += '\t'; break;
      case 'u': append_utf8(out, code_point()); break;
      default: fail("unknown escape");
    }
  }

  std::uint32_t hex4() {
    std::uint32_t value = 0;
    for (int i = 0; i < 4; ++i, ++position_) {
      const char c = peek();
      if (is_digit(c)) value = value * 16 + static_cast<std::uint32_t>(c - '0');
      else if (c >= 'a' && c <= 'f') value = value * 16 + static_cast<std::uint32_t>(c - 'a' + 10);
      else if (c >= 'A' && c <= 'F') value = value * 16 + static_cast<std::uint32_t>(c - 'A' + 10);
      else fail("expected 4 hex digits");
    }
    return value;
  }

  // \u has only 16 bits. Characters beyond that, such as most emoji, are written as two \u
  // escapes in a row, a "surrogate pair".
  std::uint32_t code_point() {
    const std::uint32_t first = hex4();
    if (first < 0xD800 || first > 0xDFFF) return first;
    if (first > 0xDBFF || !accept('\\') || !accept('u')) fail("broken surrogate pair");
    const std::uint32_t second = hex4();
    if (second < 0xDC00 || second > 0xDFFF) fail("broken surrogate pair");
    return 0x10000 + ((first - 0xD800) << 10) + (second - 0xDC00);
  }

  // UTF-8: the first byte says how many follow, and every following byte carries 6 bits.
  static void append_utf8(std::string& out, std::uint32_t code) {
    const auto put = [&out](std::uint32_t byte) { out += static_cast<char>(byte); };
    const auto put_rest = [&](int shift) { put(0x80 | ((code >> shift) & 0x3F)); };
    if (code < 0x80) {
      put(code);
    } else if (code < 0x800) {
      put(0xC0 | code >> 6);
      put_rest(0);
    } else if (code < 0x10000) {
      put(0xE0 | code >> 12);
      put_rest(6);
      put_rest(0);
    } else {
      put(0xF0 | code >> 18);
      put_rest(12);
      put_rest(6);
      put_rest(0);
    }
  }

  std::string_view text_;
  std::size_t position_ = 0;
};

}  // namespace detail

// Reads one JSON object without nesting, such as {"led":"red","on":true,"level":3}. All values
// come back as text: strings without quotes and escapes, everything else as it was written.
// Throws ParseError for anything that is not valid JSON, for nested objects and arrays, and for
// duplicate keys.
inline std::map<std::string, std::string> parse_flat_json(std::string_view text) {
  return detail::FlatJsonParser(text).object();
}

}  // namespace nk
