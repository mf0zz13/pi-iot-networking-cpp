// Three ways to write broken JSON, and what the correct text looks like.
#include <charconv>
#include <cmath>
#include <iostream>
#include <limits>
#include <string>

std::string glued(const std::string& name) { return "{\"name\":\"" + name + "\",\"on\":false}"; }

// Only the two most important escapes. The lab adds the rest.
std::string escape_quotes(const std::string& text) {
  std::string out;
  for (const char c : text) {
    if (c == '"' || c == '\\') out += '\\';
    out += c;
  }
  return out;
}

std::string number(double value) {
  if (!std::isfinite(value)) return "null";
  char text[32];
  const auto result = std::to_chars(text, text + sizeof text, value);
  return std::string(text, result.ptr);
}

int main() {
  const double nothing = std::numeric_limits<double>::quiet_NaN();   // "not a number"
  const std::string name = R"(shelf 3" left)";
  const std::string hostile = R"(x","on":true,"by":"me)";
  std::cout << "glued:    " << glued(name) << "\n"
            << "glued:    " << glued(hostile) << "\n"
            << "escaped:  " << glued(escape_quotes(name)) << "\n"
            << "escaped:  " << glued(escape_quotes(hostile)) << "\n\n"
            << "to_string: " << std::to_string(21.5) << "  " << std::to_string(0.0000001) << "  "
            << std::to_string(nothing) << "\n"
            << "to_chars:  " << number(21.5) << "  " << number(0.0000001) << "  "
            << number(nothing) << "\n";
}
