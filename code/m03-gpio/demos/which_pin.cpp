// "Pin 22": which one is meant? Shows both readings of a number on the Pi's 40-pin header.
//   which_pin NUMBER
#include <array>
#include <iostream>
#include <string>
#include <string_view>

// Header pins 1 to 40 of a Pi 4B, in the order of their places.
constexpr std::array<std::string_view, 40> header{
    "3V3",    "5V",     "GPIO2",  "5V",     "GPIO3",  "GND",    "GPIO4",  "GPIO14",
    "GND",    "GPIO15", "GPIO17", "GPIO18", "GPIO27", "GND",    "GPIO22", "GPIO23",
    "3V3",    "GPIO24", "GPIO10", "GND",    "GPIO9",  "GPIO25", "GPIO11", "GPIO8",
    "GND",    "GPIO7",  "GPIO0",  "GPIO1",  "GPIO5",  "GND",    "GPIO6",  "GPIO12",
    "GPIO13", "GND",    "GPIO19", "GPIO16", "GPIO26", "GPIO20", "GND",    "GPIO21"};

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: which_pin NUMBER\n";
    return 2;
  }
  const std::string number = argv[1];

  std::cout << "as a name:   ";
  bool found = false;
  for (std::size_t i = 0; i < header.size(); ++i) {
    if (header[i] == "GPIO" + number) {
      std::cout << "GPIO" << number << " is at header pin " << i + 1 << "\n";
      found = true;
    }
  }
  if (!found) std::cout << "no GPIO" << number << " on the header\n";

  std::cout << "as a place:  ";
  found = false;
  for (std::size_t i = 0; i < header.size(); ++i) {
    if (std::to_string(i + 1) == number) {
      std::cout << "header pin " << number << " is " << header[i]
                << (header[i] == "5V" ? "   KEEP AWAY" : "") << "\n";
      found = true;
    }
  }
  if (!found) std::cout << "no header pin " << number << "\n";
  return 0;
}
