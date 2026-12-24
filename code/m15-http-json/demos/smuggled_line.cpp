// What happens when text from outside is copied into a header.
#include <iostream>
#include <string>
#include <string_view>

std::string answer(const std::string& device_name) {
  return "HTTP/1.1 200 OK\r\nX-Device: " + device_name + "\r\nContent-Length: 2\r\n\r\nok";
}

// A header value may hold any printable character, and a tab. A line end is not printable.
bool is_safe_value(std::string_view text) {
  for (const char c : text) {
    const auto byte = static_cast<unsigned char>(c);
    if ((byte < 0x20 && c != '\t') || byte == 0x7F) return false;
  }
  return true;
}

int main() {
  const std::string honest = "kitchen";
  const std::string hostile = "x\r\nContent-Length: 0\r\nSet-Cookie: user=admin";
  std::cout << answer(honest) << "\n\n" << answer(hostile) << "\n\n";
  std::cout << "honest name safe?  " << std::boolalpha << is_safe_value(honest) << "\n"
            << "hostile name safe? " << is_safe_value(hostile) << "\n";
}
