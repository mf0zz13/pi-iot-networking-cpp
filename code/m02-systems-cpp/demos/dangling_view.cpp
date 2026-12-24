// A view that outlives its text. This program has a real memory bug: run it with the sanitizer.
#include <iostream>
#include <string>
#include <string_view>

std::string_view log_name(int day) {
  const std::string name = "/var/tmp/temperature-log-" + std::to_string(day) + ".csv";
  return name;  // the string dies here; the view still points at its characters
}

int main() {
  std::cout << log_name(7) << "\n";
  return 0;
}
