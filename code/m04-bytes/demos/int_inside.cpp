// C++ does not calculate with bytes. It turns them into int first, and that shows in three places.
//   int_inside [WIDTH]     WIDTH: how far to shift in the third part (default 31)
#include <charconv>
#include <cstdint>
#include <iostream>
#include <string_view>

int main(int argc, char** argv) {
  unsigned width = 31;
  if (argc == 2) {
    const std::string_view text = argv[1];
    const char* end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, width);
    if (result.ec != std::errc{} || result.ptr != end) {
      std::cerr << "int_inside: '" << text << "' is not a whole number\n";
      return 1;
    }
  }
  std::cout << std::hex << std::boolalpha;

  // 1. Turning a byte inside out
  const std::uint8_t status = 0x0B;
  std::cout << "status has " << sizeof status << " byte, ~status has " << sizeof(~status) << "\n";
  std::cout << "~status               " << ~status << "\n";
  std::cout << "cast back to a byte   " << int{static_cast<std::uint8_t>(~status)} << "\n";
  const int inverted = ~status;
  std::cout << "equal to 0xF4         " << (inverted == 0xF4) << "\n\n";

  // 2. Moving a byte to the top of a larger number
  const std::uint8_t top = 0x80;
  const std::uint64_t too_late = top << 24;
  const std::uint64_t in_time = std::uint64_t{top} << 24;
  std::cout << "top << 24                 " << too_late << "\n";
  std::cout << "std::uint64_t{top} << 24  " << in_time << "\n\n";

  // 3. Shifting by the whole width or more
  std::cout << "1u << " << std::dec << width << std::hex << " is " << (1u << width) << "\n";
  return 0;
}
