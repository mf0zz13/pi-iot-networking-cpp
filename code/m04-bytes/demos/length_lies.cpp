// A name with its length in front, and messages that lie about that length.
//   length_lies          five tries
//   length_lies checks   four ways to write the check, side by side
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

// The data from outside is damaged. Nothing is wrong with this program.
struct ParseError : std::runtime_error {
  using std::runtime_error::runtime_error;
};

// One byte for the length, counted in bytes, and then the bytes of the name.
std::vector<std::uint8_t> encode_name(std::string_view name) {
  if (name.size() > 255) throw std::invalid_argument("a name has at most 255 bytes");
  std::vector<std::uint8_t> message{static_cast<std::uint8_t>(name.size())};
  for (const char c : name) message.push_back(static_cast<std::uint8_t>(c));
  return message;
}

std::string decode_name(std::span<const std::uint8_t> message) {
  if (message.empty()) throw ParseError("no length byte");
  const std::size_t length = message[0];
  const std::size_t position = 1;  // the length byte has been read

  const std::size_t remaining = message.size() - position;
  if (length > remaining) {
    throw ParseError(std::to_string(length) + " bytes promised, " +
                     std::to_string(remaining) + " left");
  }
  const std::span<const std::uint8_t> text = message.subspan(position, length);
  return std::string(text.begin(), text.end());
}

void try_message(const std::string& what, const std::vector<std::uint8_t>& message) {
  std::cout << std::left << std::setw(9) << what;
  try {
    const std::string name = decode_name(message);
    std::cout << "name '" << name << "'\n";
  } catch (const ParseError& e) {
    std::cout << "refused: " << e.what() << "\n";
  }
}

// 6 bytes, and one has been read: 5 are left. What does each check say to a length?
void compare_checks() {
  const std::size_t size = 6;
  const std::size_t position = 1;
  const std::size_t huge = static_cast<std::size_t>(-1);  // the largest number of this type
  const auto say = [](bool refused) { return refused ? "refuse" : "accept"; };
  std::cout << "              length   A        B        C        D\n";
  for (const std::size_t length : {std::size_t{5}, std::size_t{6}, std::size_t{7}, huge}) {
    const bool a = position + length > size;
    const bool b = size - length < position;
    const bool c = length >= size - position;
    const bool d = length > size - position;
    std::cout << std::setw(20) << length << "   " << say(a) << "   " << say(b) << "   " << say(c)
              << "   " << say(d) << "\n";
  }
}

int main(int argc, char** argv) {
  if (argc == 2 && std::string_view(argv[1]) == "checks") {
    compare_checks();
    return 0;
  }
  try_message("honest", encode_name("porch"));
  try_message("cut off", {0x05, 'p', 'o'});
  try_message("lying", {0xFF, 'p', 'o', 'r', 'c', 'h'});
  try_message("empty", {});
  try {
    encode_name(std::string(300, 'x'));
  } catch (const std::invalid_argument& e) {
    std::cout << "too long " << e.what() << "\n";
  }
  return 0;
}
